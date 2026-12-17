#ifndef VOS_PICOCALC_PINS_H
#define VOS_PICOCALC_PINS_H

/* ClockworkPi PicoCalc + Pimoroni Pico Plus 2 W GPIO mapping */

/* LCD Display (ST7365P / ILI9488 320x320 on SPI1) */
#define PICOCALC_LCD_SPI        spi1
#define PICOCALC_LCD_SCK_PIN    10
#define PICOCALC_LCD_MOSI_PIN   11
#define PICOCALC_LCD_MISO_PIN   12
#define PICOCALC_LCD_CS_PIN     13
#define PICOCALC_LCD_DC_PIN     14
#define PICOCALC_LCD_RST_PIN    15
#define PICOCALC_LCD_BAUDRATE   (25 * 1000 * 1000)

/* Keyboard / PMU STM32F103 southbridge (I2C1, address 0x1F) */
#define PICOCALC_KBD_I2C        i2c1
#define PICOCALC_KBD_SDA_PIN    6
#define PICOCALC_KBD_SCL_PIN    7
#define PICOCALC_KBD_ADDR       0x1F
#define PICOCALC_KBD_BAUDRATE   10000

/* MicroSD Card (SPI0) - reserved for FatFs layer */
#define PICOCALC_SD_SPI         spi0
#define PICOCALC_SD_MISO_PIN    16
#define PICOCALC_SD_CS_PIN      17
#define PICOCALC_SD_SCK_PIN     18
#define PICOCALC_SD_MOSI_PIN    19
#define PICOCALC_SD_CD_PIN      22

/* Audio Stereo PWM */
#define PICOCALC_AUDIO_L_PIN    26
#define PICOCALC_AUDIO_R_PIN    27

/* Pimoroni Pico Plus 2 W onboard 8MB QMI PSRAM (CS1) */
#ifndef PIMORONI_PICO_PLUS2_W_PSRAM_CS_PIN
#define PIMORONI_PICO_PLUS2_W_PSRAM_CS_PIN 47
#endif

#define PICOCALC_PSRAM_CACHED_BASE   0x11000000u
#define PICOCALC_PSRAM_UNCACHED_BASE 0x15000000u

#endif /* VOS_PICOCALC_PINS_H */
