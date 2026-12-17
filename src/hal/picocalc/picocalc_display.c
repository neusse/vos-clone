#include "picocalc_pins.h"
#include "hal/hal.h"

#include "pico/stdlib.h"
#include "hardware/spi.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"

static int s_dma_ch = -1;
static dma_channel_config s_dma_cfg;

/* Double-buffered 8-bit big-endian scanline buffers (zero spi_set_format toggling!) */
static uint8_t s_line_buf[2][VOS_SCREEN_W * 2];

static inline void lcd_drain_rx(void) {
    while (spi_is_readable(PICOCALC_LCD_SPI)) {
        (void)spi_get_hw(PICOCALC_LCD_SPI)->dr;
    }
}

static inline void lcd_wait_idle(void) {
    while (spi_is_busy(PICOCALC_LCD_SPI)) {
        tight_loop_contents();
    }
    lcd_drain_rx();
}

static inline void lcd_cs_select(void) {
    gpio_put(PICOCALC_LCD_CS_PIN, 0);
}

static inline void lcd_cs_deselect(void) {
    lcd_wait_idle();
    gpio_put(PICOCALC_LCD_CS_PIN, 1);
}

static void lcd_write_cmd(uint8_t cmd) {
    gpio_put(PICOCALC_LCD_DC_PIN, 0);
    lcd_cs_select();
    spi_write_blocking(PICOCALC_LCD_SPI, &cmd, 1);
    lcd_cs_deselect();
}

static void lcd_write_data(const uint8_t *data, size_t len) {
    if (len == 0) return;
    gpio_put(PICOCALC_LCD_DC_PIN, 1);
    lcd_cs_select();
    spi_write_blocking(PICOCALC_LCD_SPI, data, len);
    lcd_cs_deselect();
}

static void lcd_cmd_data(uint8_t cmd, const uint8_t *data, size_t len) {
    lcd_write_cmd(cmd);
    lcd_write_data(data, len);
}

static void lcd_cmd_u8(uint8_t cmd, uint8_t val) {
    lcd_cmd_data(cmd, &val, 1);
}

void picocalc_display_init(void) {
    /* Stay in 8-bit SPI mode permanently to avoid PL022 SSE clock glitches */
    spi_init(PICOCALC_LCD_SPI, PICOCALC_LCD_BAUDRATE);
    spi_set_format(PICOCALC_LCD_SPI, 8, SPI_CPOL_0, SPI_CPHA_0, SPI_MSB_FIRST);

    gpio_set_function(PICOCALC_LCD_SCK_PIN, GPIO_FUNC_SPI);
    gpio_set_function(PICOCALC_LCD_MOSI_PIN, GPIO_FUNC_SPI);
    gpio_set_function(PICOCALC_LCD_MISO_PIN, GPIO_FUNC_SPI);

    gpio_init(PICOCALC_LCD_CS_PIN);
    gpio_set_dir(PICOCALC_LCD_CS_PIN, GPIO_OUT);
    gpio_put(PICOCALC_LCD_CS_PIN, 1);

    gpio_init(PICOCALC_LCD_DC_PIN);
    gpio_set_dir(PICOCALC_LCD_DC_PIN, GPIO_OUT);
    gpio_put(PICOCALC_LCD_DC_PIN, 1);

    gpio_init(PICOCALC_LCD_RST_PIN);
    gpio_set_dir(PICOCALC_LCD_RST_PIN, GPIO_OUT);

    /* Clean hardware reset */
    gpio_put(PICOCALC_LCD_RST_PIN, 1);
    sleep_ms(20);
    gpio_put(PICOCALC_LCD_RST_PIN, 0);
    sleep_ms(50);
    gpio_put(PICOCALC_LCD_RST_PIN, 1);
    sleep_ms(150);

    /* ST7365P / ILI9488-compatible init sequence for ClockworkPi PicoCalc 320x320 IPS */
    lcd_write_cmd(0x01); /* SWRESET */
    sleep_ms(150);

    lcd_cmd_u8(0xF0, 0xC3); /* Command Set Control: enable extension 1 */
    lcd_cmd_u8(0xF0, 0x96); /* Command Set Control: enable extension 2 */

    lcd_cmd_u8(0x36, 0x48); /* MADCTL: MX + BGR */
    lcd_cmd_u8(0x3A, 0x55); /* COLMOD: 16-bit RGB565 over SPI */

    lcd_cmd_u8(0xB4, 0x01); /* Display Inversion Control */
    {
        const uint8_t b6[] = { 0x02, 0x02, 0x3B };
        lcd_cmd_data(0xB6, b6, sizeof(b6)); /* Display Function Control (GRAM mode) */
    }
    {
        const uint8_t e8[] = { 0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33 };
        lcd_cmd_data(0xE8, e8, sizeof(e8)); /* Display Output Ctrl Adjust */
    }
    lcd_cmd_u8(0xC1, 0x06); /* Power Control 2 */
    lcd_cmd_u8(0xC2, 0xA7); /* Power Control 3 */
    lcd_cmd_u8(0xC5, 0x18); /* VCOM Control */
    {
        const uint8_t e0[] = { 0xF0, 0x09, 0x0B, 0x06, 0x04, 0x15, 0x2F,
                               0x54, 0x42, 0x3C, 0x17, 0x14, 0x18, 0x1B };
        lcd_cmd_data(0xE0, e0, sizeof(e0)); /* Positive Gamma */
    }
    {
        const uint8_t e1[] = { 0xE0, 0x09, 0x0B, 0x06, 0x04, 0x03, 0x2B,
                               0x43, 0x42, 0x3B, 0x16, 0x14, 0x17, 0x1B };
        lcd_cmd_data(0xE1, e1, sizeof(e1)); /* Negative Gamma */
    }

    lcd_cmd_u8(0xF0, 0x3C); /* Disable extension 1 */
    lcd_cmd_u8(0xF0, 0x69); /* Disable extension 2 */

    /* Explicitly reset hardware vertical scroll to 0 so prior firmware state cannot fold screen */
    {
        const uint8_t vscrdef[] = { 0x00, 0x00, 0x01, 0x40, 0x00, 0x00 }; /* TFA=0, VSA=320, BFA=0 */
        lcd_cmd_data(0x33, vscrdef, sizeof(vscrdef));
        const uint8_t vscrsadd[] = { 0x00, 0x00 };
        lcd_cmd_data(0x37, vscrsadd, sizeof(vscrsadd));
    }

    lcd_write_cmd(0x13); /* NORON (Normal Display Mode On) */
    lcd_write_cmd(0x21); /* INVON (IPS panel polarity) */
    lcd_write_cmd(0x11); /* SLPOUT */
    sleep_ms(120);
    lcd_write_cmd(0x29); /* DISPON */
    sleep_ms(50);

    /* Claim DMA channel for 8-bit SPI1 transfers (matches permanent 8-bit SPI format) */
    s_dma_ch = dma_claim_unused_channel(true);
    s_dma_cfg = dma_channel_get_default_config(s_dma_ch);
    channel_config_set_transfer_data_size(&s_dma_cfg, DMA_SIZE_8);
    channel_config_set_dreq(&s_dma_cfg, spi_get_dreq(PICOCALC_LCD_SPI, true));
    channel_config_set_read_increment(&s_dma_cfg, true);
    channel_config_set_write_increment(&s_dma_cfg, false);
}

static inline void pack_scanline_be(const vos_color_t *src, uint8_t *dst) {
    for (int x = 0; x < VOS_SCREEN_W; x++) {
        uint16_t c = src[x];
        dst[x * 2]     = (uint8_t)(c >> 8);
        dst[x * 2 + 1] = (uint8_t)(c & 0xFFu);
    }
}

void picocalc_display_present(const vos_color_t *fb) {
    const uint8_t col[4] = { 0x00, 0x00, (uint8_t)((VOS_SCREEN_W - 1) >> 8), (uint8_t)((VOS_SCREEN_W - 1) & 0xFF) };
    const uint8_t row[4] = { 0x00, 0x00, (uint8_t)((VOS_SCREEN_H - 1) >> 8), (uint8_t)((VOS_SCREEN_H - 1) & 0xFF) };

    lcd_cmd_data(0x2A, col, 4);
    lcd_cmd_data(0x2B, row, 4);
    lcd_write_cmd(0x2C); /* RAMWR */

    /* Stream all 320 scanlines in permanent 8-bit SPI mode via double-buffered DMA */
    gpio_put(PICOCALC_LCD_DC_PIN, 1);
    lcd_cs_select();

    pack_scanline_be(fb, s_line_buf[0]);
    for (int y = 0; y < VOS_SCREEN_H; y++) {
        int cur = y & 1;
        int nxt = cur ^ 1;

        dma_channel_configure(
            s_dma_ch,
            &s_dma_cfg,
            &spi_get_hw(PICOCALC_LCD_SPI)->dr,
            s_line_buf[cur],
            (uint32_t)(VOS_SCREEN_W * 2),
            true
        );

        if (y + 1 < VOS_SCREEN_H) {
            pack_scanline_be(fb + (size_t)(y + 1) * VOS_SCREEN_W, s_line_buf[nxt]);
        }

        dma_channel_wait_for_finish_blocking(s_dma_ch);
        lcd_drain_rx();
    }

    lcd_cs_deselect();
}
