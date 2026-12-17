#include "picocalc_pins.h"
#include "pico/stdlib.h"
#include "hardware/i2c.h"
#include "hardware/gpio.h"

#include <stdbool.h>
#include <stdint.h>

#define REG_ID_BKL   0x05u /* LCD backlight brightness (0..255) */
#define REG_ID_FIF   0x09u /* Keyboard FIFO dequeue (2 bytes: state, keycode) */
#define REG_ID_BK2   0x0Au /* Keyboard backlight brightness (0..255) */
#define REG_ID_BAT   0x0Bu /* Battery level (bit 7 = charging, bits 6..0 = 0..100%) */
#define REG_WRITE    0x80u

#define I2C_TIMEOUT_US 50000u

static uint8_t s_lcd_backlight = 180;

void picocalc_keyboard_init(void) {
    i2c_init(PICOCALC_KBD_I2C, PICOCALC_KBD_BAUDRATE);
    gpio_set_function(PICOCALC_KBD_SDA_PIN, GPIO_FUNC_I2C);
    gpio_set_function(PICOCALC_KBD_SCL_PIN, GPIO_FUNC_I2C);
    gpio_pull_up(PICOCALC_KBD_SDA_PIN);
    gpio_pull_up(PICOCALC_KBD_SCL_PIN);
    sleep_ms(20);
}

void picocalc_set_backlight(uint8_t level) {
    s_lcd_backlight = level;
    uint8_t msg[2] = { (uint8_t)(REG_ID_BKL | REG_WRITE), level };
    i2c_write_timeout_us(PICOCALC_KBD_I2C, PICOCALC_KBD_ADDR, msg, 2, false, I2C_TIMEOUT_US);
}

uint8_t picocalc_get_backlight(void) {
    return s_lcd_backlight;
}

bool picocalc_keyboard_poll_raw(uint8_t *state, uint8_t *keycode) {
    uint8_t reg = REG_ID_FIF;
    uint8_t buf[2] = { 0, 0 };

    int wr = i2c_write_timeout_us(PICOCALC_KBD_I2C, PICOCALC_KBD_ADDR, &reg, 1, false, I2C_TIMEOUT_US);
    if (wr != 1) {
        return false;
    }
    int rd = i2c_read_timeout_us(PICOCALC_KBD_I2C, PICOCALC_KBD_ADDR, buf, 2, false, I2C_TIMEOUT_US);
    if (rd != 2) {
        return false;
    }

    if (buf[0] == 0 && buf[1] == 0) {
        return false;
    }

    *state = buf[0];
    *keycode = buf[1];
    return true;
}

bool picocalc_read_battery(int *percent, bool *charging) {
    uint8_t reg = REG_ID_BAT;
    uint8_t buf[2] = { 0, 0 };

    int wr = i2c_write_timeout_us(PICOCALC_KBD_I2C, PICOCALC_KBD_ADDR, &reg, 1, false, I2C_TIMEOUT_US);
    if (wr != 1) {
        return false;
    }
    int rd = i2c_read_timeout_us(PICOCALC_KBD_I2C, PICOCALC_KBD_ADDR, buf, 2, false, I2C_TIMEOUT_US);
    if (rd != 2) {
        return false;
    }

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
