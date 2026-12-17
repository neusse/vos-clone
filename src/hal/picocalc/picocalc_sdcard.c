#include "picocalc_pins.h"
#include "ff.h"
#include "diskio.h"

#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/gpio.h"

#include <stdbool.h>
#include <stdint.h>

#define SD_INIT_BAUDRATE (400 * 1000)
#define SD_RUN_BAUDRATE  (16 * 1000 * 1000)

/* Card type flags */
#define CT_NONE  0x00u
#define CT_SD1   0x01u
#define CT_SD2   0x02u
#define CT_BLOCK 0x04u

static volatile DSTATUS s_stat = STA_NOINIT;
static uint8_t s_card_type = CT_NONE;
static bool s_spi_inited = false;

static inline void sd_cs_high(void) {
    gpio_put(PICOCALC_SD_CS_PIN, 1);
}

static inline void sd_cs_low(void) {
    gpio_put(PICOCALC_SD_CS_PIN, 0);
}

static uint8_t sd_xfer(uint8_t tx) {
    uint8_t rx = 0xFF;
    spi_write_read_blocking(PICOCALC_SD_SPI, &tx, &rx, 1);
    return rx;
}

static void sd_deselect(void) {
    sd_cs_high();
    (void)sd_xfer(0xFF);
}

static bool sd_wait_ready(uint32_t timeout_ms) {
    absolute_time_t deadline = make_timeout_time_ms(timeout_ms);
    while (!time_reached(deadline)) {
        if (sd_xfer(0xFF) == 0xFF) {
            return true;
        }
    }
    return false;
}

static bool sd_select(void) {
    sd_cs_low();
    (void)sd_xfer(0xFF);
    if (sd_wait_ready(500)) {
        return true;
    }
    sd_deselect();
    return false;
}

static uint8_t sd_send_cmd(uint8_t cmd, uint32_t arg) {
    if (cmd & 0x80u) {
        cmd &= 0x7Fu;
        uint8_t r = sd_send_cmd(55, 0);
        if (r > 1) return r;
    }

    if (cmd != 12) {
        sd_deselect();
        if (!sd_select()) return 0xFF;
    }

    uint8_t crc = 0x01u;
    if (cmd == 0) crc = 0x95u;
    else if (cmd == 8) crc = 0x87u;

    uint8_t pkt[6] = {
        (uint8_t)(0x40u | cmd),
        (uint8_t)(arg >> 24),
        (uint8_t)(arg >> 16),
        (uint8_t)(arg >> 8),
        (uint8_t)(arg),
        crc
    };
    spi_write_blocking(PICOCALC_SD_SPI, pkt, 6);

    if (cmd == 12) {
        (void)sd_xfer(0xFF); /* Skip stuff byte on STOP_TRANSMISSION */
    }

    uint8_t res = 0xFF;
    for (int i = 0; i < 10; i++) {
        res = sd_xfer(0xFF);
        if ((res & 0x80u) == 0) break;
    }
    return res;
}

static bool sd_recv_datablock(uint8_t *buf, size_t len) {
    absolute_time_t deadline = make_timeout_time_ms(200);
    uint8_t token = 0xFF;
    while (!time_reached(deadline)) {
        token = sd_xfer(0xFF);
        if (token != 0xFF) break;
    }
    if (token != 0xFEu) {
        return false;
    }

    spi_read_blocking(PICOCALC_SD_SPI, 0xFF, buf, len);
    (void)sd_xfer(0xFF); /* Discard 16-bit CRC */
    (void)sd_xfer(0xFF);
    return true;
}

static bool sd_xmit_datablock(const uint8_t *buf, uint8_t token) {
    if (!sd_wait_ready(500)) return false;
    (void)sd_xfer(token);
    if (token != 0xFDu) {
        spi_write_blocking(PICOCALC_SD_SPI, buf, 512);
        (void)sd_xfer(0xFF); /* Dummy CRC */
        (void)sd_xfer(0xFF);
        uint8_t resp = sd_xfer(0xFF);
        if ((resp & 0x1Fu) != 0x05u) {
            return false;
        }
    }
    return true;
}

void picocalc_sd_hw_init(void) {
    if (s_spi_inited) return;

    spi_init(PICOCALC_SD_SPI, SD_INIT_BAUDRATE);
    spi_set_format(PICOCALC_SD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);

    gpio_set_function(PICOCALC_SD_SCK_PIN, GPIO_FUNC_SPI);
    gpio_set_function(PICOCALC_SD_MOSI_PIN, GPIO_FUNC_SPI);
    gpio_set_function(PICOCALC_SD_MISO_PIN, GPIO_FUNC_SPI);
    gpio_pull_up(PICOCALC_SD_MISO_PIN);

    gpio_init(PICOCALC_SD_CS_PIN);
    gpio_set_dir(PICOCALC_SD_CS_PIN, GPIO_OUT);
    gpio_put(PICOCALC_SD_CS_PIN, 1);

    gpio_init(PICOCALC_SD_CD_PIN);
    gpio_set_dir(PICOCALC_SD_CD_PIN, GPIO_IN);
    gpio_pull_up(PICOCALC_SD_CD_PIN);

    s_spi_inited = true;
}

bool picocalc_sd_card_inserted(void) {
    picocalc_sd_hw_init();
    /* Card detect switch is active-low on PicoCalc */
    return gpio_get(PICOCALC_SD_CD_PIN) == 0;
}

void picocalc_sd_mark_removed(void) {
    s_stat = STA_NOINIT;
    s_card_type = CT_NONE;
}

DSTATUS disk_status(BYTE pdrv) {
    if (pdrv != 0) return STA_NOINIT;
    return s_stat;
}

DSTATUS disk_initialize(BYTE pdrv) {
    if (pdrv != 0) return STA_NOINIT;

    picocalc_sd_hw_init();
    spi_set_baudrate(PICOCALC_SD_SPI, SD_INIT_BAUDRATE);

    s_stat = STA_NOINIT;
    s_card_type = CT_NONE;

    /* >= 80 dummy clocks with CS high */
    sd_cs_high();
    for (int i = 0; i < 10; i++) {
        (void)sd_xfer(0xFF);
    }

    if (sd_send_cmd(0, 0) == 1) {
        absolute_time_t deadline = make_timeout_time_ms(1000);
        if (sd_send_cmd(8, 0x000001AAu) == 1) {
            /* SDv2 */
            uint8_t ocr[4];
            for (int i = 0; i < 4; i++) ocr[i] = sd_xfer(0xFF);
            if (ocr[2] == 0x01u && ocr[3] == 0xAAu) {
                while (!time_reached(deadline) && sd_send_cmd(0x80u | 41u, 1u << 30) != 0) {
                    sleep_ms(1);
                }
                if (!time_reached(deadline) && sd_send_cmd(58, 0) == 0) {
                    for (int i = 0; i < 4; i++) ocr[i] = sd_xfer(0xFF);
                    s_card_type = (ocr[0] & 0x40u) ? (CT_SD2 | CT_BLOCK) : CT_SD2;
                }
            }
        } else {
            /* SDv1 */
            while (!time_reached(deadline) && sd_send_cmd(0x80u | 41u, 0) != 0) {
                sleep_ms(1);
            }
            if (!time_reached(deadline) && sd_send_cmd(16, 512) == 0) {
                s_card_type = CT_SD1;
            }
        }
    }

    sd_deselect();

    if (s_card_type != CT_NONE) {
        spi_set_baudrate(PICOCALC_SD_SPI, SD_RUN_BAUDRATE);
        s_stat &= (DSTATUS)~STA_NOINIT;
    }

    return s_stat;
}

DRESULT disk_read(BYTE pdrv, BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0 || count == 0) return RES_PARERR;
    if (s_stat & STA_NOINIT) return RES_NOTRDY;

    uint32_t addr = (uint32_t)sector;
    if (!(s_card_type & CT_BLOCK)) addr *= 512u;

    if (count == 1) {
        if (sd_send_cmd(17, addr) == 0 && sd_recv_datablock(buff, 512)) {
            count = 0;
        }
    } else {
        if (sd_send_cmd(18, addr) == 0) {
            do {
                if (!sd_recv_datablock(buff, 512)) break;
                buff += 512;
            } while (--count);
            (void)sd_send_cmd(12, 0);
        }
    }
    sd_deselect();
    return (count == 0) ? RES_OK : RES_ERROR;
}

DRESULT disk_write(BYTE pdrv, const BYTE *buff, LBA_t sector, UINT count) {
    if (pdrv != 0 || count == 0) return RES_PARERR;
    if (s_stat & STA_NOINIT) return RES_NOTRDY;

    uint32_t addr = (uint32_t)sector;
    if (!(s_card_type & CT_BLOCK)) addr *= 512u;

    if (count == 1) {
        if (sd_send_cmd(24, addr) == 0 && sd_xmit_datablock(buff, 0xFEu)) {
            count = 0;
        }
    } else {
        if (s_card_type & (CT_SD1 | CT_SD2)) {
            (void)sd_send_cmd(0x80u | 23u, count);
        }
        if (sd_send_cmd(25, addr) == 0) {
            do {
                if (!sd_xmit_datablock(buff, 0xFCu)) break;
                buff += 512;
            } while (--count);
            if (!sd_xmit_datablock(NULL, 0xFDu)) {
                count = 1;
            }
        }
    }
    sd_deselect();
    return (count == 0) ? RES_OK : RES_ERROR;
}

DRESULT disk_ioctl(BYTE pdrv, BYTE cmd, void *buff) {
    if (pdrv != 0) return RES_PARERR;
    if (s_stat & STA_NOINIT) return RES_NOTRDY;

    DRESULT res = RES_ERROR;
    switch (cmd) {
        case CTRL_SYNC:
            if (sd_select()) {
                res = RES_OK;
                sd_deselect();
            }
            break;
        case GET_SECTOR_SIZE:
            *(WORD *)buff = 512;
            res = RES_OK;
            break;
        case GET_BLOCK_SIZE:
            *(DWORD *)buff = 1;
            res = RES_OK;
            break;
        default:
            res = RES_PARERR;
            break;
    }
    return res;
}
