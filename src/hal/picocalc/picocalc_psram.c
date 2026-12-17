#include "picocalc_pins.h"
#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/regs/qmi.h"
#include "hardware/regs/xip.h"
#include "hardware/structs/qmi.h"
#include "hardware/structs/xip_ctrl.h"
#include "hardware/sync.h"

#include <stddef.h>
#include <stdint.h>

static size_t s_psram_size = 0;
static size_t s_psram_offset = 0;

size_t __no_inline_not_in_flash_func(picocalc_psram_init)(void) {
    gpio_set_function(PIMORONI_PICO_PLUS2_W_PSRAM_CS_PIN, GPIO_FUNC_XIP_CS1);
    s_psram_size = 0;
    s_psram_offset = 0;

    uint32_t ints = save_and_disable_interrupts();

    /* Enable QMI direct mode to query PSRAM ID on CS1 */
    qmi_hw->direct_csr = (30u << QMI_DIRECT_CSR_CLKDIV_LSB) | QMI_DIRECT_CSR_EN_BITS;
    while ((qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) != 0) {
        tight_loop_contents();
    }

    /* Exit QPI mode first (0xF5) in case of warm reboot */
    qmi_hw->direct_csr |= QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
    qmi_hw->direct_tx = QMI_DIRECT_TX_OE_BITS |
                        (QMI_DIRECT_TX_IWIDTH_VALUE_Q << QMI_DIRECT_TX_IWIDTH_LSB) |
                        0xF5u;
    while ((qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) != 0) {
        tight_loop_contents();
    }
    (void)qmi_hw->direct_rx;
    qmi_hw->direct_csr &= ~QMI_DIRECT_CSR_ASSERT_CS1N_BITS;

    /* Read PSRAM JEDEC ID (0x9F) -> KGD (byte 5) & EID (byte 6) */
    qmi_hw->direct_csr |= QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
    uint8_t kgd = 0;
    uint8_t eid = 0;
    for (size_t i = 0; i < 7; i++) {
        qmi_hw->direct_tx = (i == 0) ? 0x9Fu : 0xFFu;
        while ((qmi_hw->direct_csr & QMI_DIRECT_CSR_TXEMPTY_BITS) == 0) {
            tight_loop_contents();
        }
        while ((qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) != 0) {
            tight_loop_contents();
        }
        uint8_t rx = (uint8_t)qmi_hw->direct_rx;
        if (i == 5) {
            kgd = rx;
        } else if (i == 6) {
            eid = rx;
        }
    }
    qmi_hw->direct_csr &= ~(QMI_DIRECT_CSR_ASSERT_CS1N_BITS | QMI_DIRECT_CSR_EN_BITS);

    if (kgd != 0x5Du) {
        restore_interrupts(ints);
        return 0;
    }

    /* Reset and enter QPI mode: 0x66 (RESETEN), 0x99 (RESET), 0x35 (ENTER QPI) */
    qmi_hw->direct_csr = (30u << QMI_DIRECT_CSR_CLKDIV_LSB) | QMI_DIRECT_CSR_EN_BITS;
    while ((qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) != 0) {
        tight_loop_contents();
    }

    for (uint8_t i = 0; i < 3; i++) {
        qmi_hw->direct_csr |= QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
        if (i == 0) {
            qmi_hw->direct_tx = 0x66u;
        } else if (i == 1) {
            qmi_hw->direct_tx = 0x99u;
        } else {
            qmi_hw->direct_tx = 0x35u;
        }
        while ((qmi_hw->direct_csr & QMI_DIRECT_CSR_BUSY_BITS) != 0) {
            tight_loop_contents();
        }
        qmi_hw->direct_csr &= ~QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
        for (size_t j = 0; j < 20; j++) {
            __asm volatile("nop");
        }
        (void)qmi_hw->direct_rx;
    }
    qmi_hw->direct_csr &= ~(QMI_DIRECT_CSR_ASSERT_CS1N_BITS | QMI_DIRECT_CSR_EN_BITS);

    /* Configure QMI M1 window for quad-mode PSRAM access */
    qmi_hw->m[1].timing =
        (QMI_M0_TIMING_PAGEBREAK_VALUE_1024 << QMI_M0_TIMING_PAGEBREAK_LSB) |
        (3u << QMI_M0_TIMING_SELECT_HOLD_LSB) |
        (1u << QMI_M0_TIMING_COOLDOWN_LSB) |
        (1u << QMI_M0_TIMING_RXDELAY_LSB) |
        (16u << QMI_M0_TIMING_MAX_SELECT_LSB) |
        (7u << QMI_M0_TIMING_MIN_DESELECT_LSB) |
        (2u << QMI_M0_TIMING_CLKDIV_LSB);

    qmi_hw->m[1].rfmt =
        (QMI_M0_RFMT_PREFIX_WIDTH_VALUE_Q << QMI_M0_RFMT_PREFIX_WIDTH_LSB) |
        (QMI_M0_RFMT_ADDR_WIDTH_VALUE_Q   << QMI_M0_RFMT_ADDR_WIDTH_LSB) |
        (QMI_M0_RFMT_SUFFIX_WIDTH_VALUE_Q << QMI_M0_RFMT_SUFFIX_WIDTH_LSB) |
        (QMI_M0_RFMT_DUMMY_WIDTH_VALUE_Q  << QMI_M0_RFMT_DUMMY_WIDTH_LSB) |
        (QMI_M0_RFMT_DUMMY_LEN_VALUE_24   << QMI_M0_RFMT_DUMMY_LEN_LSB) |
        (QMI_M0_RFMT_DATA_WIDTH_VALUE_Q   << QMI_M0_RFMT_DATA_WIDTH_LSB) |
        (QMI_M0_RFMT_PREFIX_LEN_VALUE_8   << QMI_M0_RFMT_PREFIX_LEN_LSB) |
        (QMI_M0_RFMT_SUFFIX_LEN_VALUE_NONE << QMI_M0_RFMT_SUFFIX_LEN_LSB);

    qmi_hw->m[1].rcmd = (0xEBu << QMI_M0_RCMD_PREFIX_LSB);

    qmi_hw->m[1].wfmt =
        (QMI_M0_WFMT_PREFIX_WIDTH_VALUE_Q << QMI_M0_WFMT_PREFIX_WIDTH_LSB) |
        (QMI_M0_WFMT_ADDR_WIDTH_VALUE_Q   << QMI_M0_WFMT_ADDR_WIDTH_LSB) |
        (QMI_M0_WFMT_SUFFIX_WIDTH_VALUE_Q << QMI_M0_WFMT_SUFFIX_WIDTH_LSB) |
        (QMI_M0_WFMT_DUMMY_WIDTH_VALUE_Q  << QMI_M0_WFMT_DUMMY_WIDTH_LSB) |
        (QMI_M0_WFMT_DUMMY_LEN_VALUE_NONE << QMI_M0_WFMT_DUMMY_LEN_LSB) |
        (QMI_M0_WFMT_DATA_WIDTH_VALUE_Q   << QMI_M0_WFMT_DATA_WIDTH_LSB) |
        (QMI_M0_WFMT_PREFIX_LEN_VALUE_8   << QMI_M0_WFMT_PREFIX_LEN_LSB) |
        (QMI_M0_WFMT_SUFFIX_LEN_VALUE_NONE << QMI_M0_WFMT_SUFFIX_LEN_LSB);

    qmi_hw->m[1].wcmd = (0x38u << QMI_M0_WCMD_PREFIX_LSB);

    /* Enable writes to M1 XIP window */
    xip_ctrl_hw->ctrl |= XIP_CTRL_WRITABLE_M1_BITS;

    restore_interrupts(ints);

    size_t detected = 1024u * 1024u;
    uint8_t size_id = eid >> 5;
    if (eid == 0x26u || size_id == 2u) {
        detected *= 8u;
    } else if (size_id == 0u) {
        detected *= 2u;
    } else if (size_id == 1u) {
        detected *= 4u;
    }

    /* Verify write/readback via uncached alias */
    volatile uint32_t *probe = (volatile uint32_t *)PICOCALC_PSRAM_UNCACHED_BASE;
    probe[0] = 0x564F5332u; /* "VOS2" */
    if (probe[0] != 0x564F5332u) {
        return 0;
    }
    probe[0] = 0;

    s_psram_size = detected;
    return s_psram_size;
}

size_t picocalc_psram_size(void) {
    return s_psram_size;
}

void *picocalc_psram_base(void) {
    return (s_psram_size > 0) ? (void *)PICOCALC_PSRAM_CACHED_BASE : NULL;
}

void *picocalc_psram_alloc(size_t bytes) {
    if (s_psram_size == 0 || bytes == 0) {
        return NULL;
    }
    size_t aligned = (bytes + 7u) & ~7u;
    if (s_psram_offset + aligned > s_psram_size) {
        return NULL;
    }
    void *ptr = (uint8_t *)PICOCALC_PSRAM_CACHED_BASE + s_psram_offset;
    s_psram_offset += aligned;
    return ptr;
}
