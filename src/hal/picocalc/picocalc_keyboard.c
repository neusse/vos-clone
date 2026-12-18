#include "picocalc_pins.h"
#include "core/vos_log.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"

#include <stdbool.h>
#include <stdint.h>

/* Matches verified Blair Leduc / ClockworkPi PicoCalc southbridge.h protocol */
#define REG_ID_KEY   0x04u /* Key count / status */
#define REG_ID_BKL   0x05u /* LCD backlight brightness (0..255) */
#define REG_ID_FIF   0x09u /* Keyboard FIFO dequeue (2 bytes: state, keycode) */
#define REG_ID_BK2   0x0Au /* Keyboard backlight brightness (0..255) */
#define REG_ID_BAT   0x0Bu /* Battery level (bit 7 = charging, bits 6..0 = 0..100%) */
#define REG_WRITE    0x80u

/* 100 ms per byte (matches SB_I2C_TIMEOUT_US in southbridge.h) */
#define I2C_TIMEOUT_PER_BYTE_US 100000u

static uint8_t s_lcd_backlight = 200;

static bool sb_write(const uint8_t *src, size_t len) {
    int rc = i2c_write_timeout_us(
        PICOCALC_KBD_I2C, PICOCALC_KBD_ADDR,
        src, len, false,
        (uint)(I2C_TIMEOUT_PER_BYTE_US * len)
    );
    return rc == (int)len;
}

static bool sb_read(uint8_t *dst, size_t len) {
    int rc = i2c_read_timeout_us(
        PICOCALC_KBD_I2C, PICOCALC_KBD_ADDR,
        dst, len, false,
        (uint)(I2C_TIMEOUT_PER_BYTE_US * len)
    );
    return rc == (int)len;
}

void picocalc_keyboard_init(void) {
    i2c_init(PICOCALC_KBD_I2C, PICOCALC_KBD_BAUDRATE);
    gpio_set_function(PICOCALC_KBD_SCL_PIN, GPIO_FUNC_I2C);
    gpio_set_function(PICOCALC_KBD_SDA_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(PICOCALC_KBD_SCL_PIN);
    gpio_pull_up(PICOCALC_KBD_SDA_PIN);
    sleep_ms(50);
}

void picocalc_set_backlight(uint8_t level) {
    s_lcd_backlight = level;
    uint8_t buf[2] = { (uint8_t)(REG_ID_BKL | REG_WRITE), level };
    bool wok = sb_write(buf, 2);
    /* Southbridge expects a 2-byte readback after register writes */
    bool rok = wok ? sb_read(buf, 2) : false;
    vos_log("BL", "set=%u wr=%d rd=%d echo=%u", (unsigned)level, wok ? 1 : 0, rok ? 1 : 0, (unsigned)buf[1]);
}

bool picocalc_sync_backlight(void) {
    uint8_t buf[2] = { REG_ID_BKL, 0 };
    if (!sb_write(buf, 1)) return false;
    if (!sb_read(buf, 2))  return false;
    s_lcd_backlight = buf[1];
    return true;
}

uint8_t picocalc_get_backlight(void) {
    return s_lcd_backlight;
}

bool picocalc_keyboard_poll_raw(uint8_t *state, uint8_t *keycode) {
    uint8_t buf[2] = { REG_ID_FIF, 0 };
    if (!sb_write(buf, 1)) return false;
    if (!sb_read(buf, 2))  return false;

    if (buf[0] == 0 && buf[1] == 0) {
        return false;
    }

    *state = buf[0];
    *keycode = buf[1];
    return true;
}

bool picocalc_read_battery(int *percent, bool *charging) {
    uint8_t buf[2] = { REG_ID_BAT, 0 };
    if (!sb_write(buf, 1)) return false;
    if (!sb_read(buf, 2))  return false;

    uint8_t raw = buf[1];
    if (charging) {
        *charging = (raw & 0x80u) != 0;
    }
    int pct = (int)(raw & 0x7Fu);
    if (pct > 100) pct = 100;
    if (percent) {
        *percent = pct;
    }
    return true;
}
