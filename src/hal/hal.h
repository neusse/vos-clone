#ifndef VOS_HAL_H
#define VOS_HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VOS_SCREEN_W 320
#define VOS_SCREEN_H 320

typedef uint16_t vos_color_t;

/* RGB888 -> RGB565 */
static inline vos_color_t vos_rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (vos_color_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/* Unified special key codes (aligned with PicoCalc STM32 scancodes where possible) */
typedef enum {
    VOS_KEY_NONE      = 0,
    VOS_KEY_BACKSPACE = 0x08,
    VOS_KEY_TAB       = 0x09,
    VOS_KEY_ENTER     = 0x0A,
    VOS_KEY_ESC       = 0xB1,
    VOS_KEY_LEFT      = 0xB4,
    VOS_KEY_UP        = 0xB5,
    VOS_KEY_DOWN      = 0xB6,
    VOS_KEY_RIGHT     = 0xB7,
    VOS_KEY_DEL       = 0xD4,
    VOS_KEY_HOME      = 0xD2,
    VOS_KEY_END       = 0xD5,
    VOS_KEY_PGUP      = 0xD6,
    VOS_KEY_PGDN      = 0xD7,
    VOS_KEY_F1        = 0x81,
    VOS_KEY_F2        = 0x82,
    VOS_KEY_F3        = 0x83,
    VOS_KEY_F4        = 0x84,
    VOS_KEY_F5        = 0x85,
    VOS_KEY_F6        = 0x86,
    VOS_KEY_F7        = 0x87,
    VOS_KEY_F8        = 0x88,
    VOS_KEY_F9        = 0x89,
    VOS_KEY_F10       = 0x90
} vos_key_t;

typedef enum {
    VOS_EVT_NONE = 0,
    VOS_EVT_KEY_DOWN,
    VOS_EVT_KEY_UP,
    VOS_EVT_MOUSE_MOVE,
    VOS_EVT_MOUSE_DOWN,
    VOS_EVT_MOUSE_UP,
    VOS_EVT_MOUSE_WHEEL,
    VOS_EVT_QUIT
} vos_evt_type_t;

typedef struct {
    vos_evt_type_t type;
    uint16_t key;       /* ASCII (32..126) or vos_key_t */
    int16_t x;          /* Pointer X (0..VOS_SCREEN_W-1) */
    int16_t y;          /* Pointer Y (0..VOS_SCREEN_H-1) */
    uint8_t button;     /* 1 = Left, 2 = Right, 3 = Middle */
    uint8_t mods;       /* Bit 0: Shift, Bit 1: Ctrl, Bit 2: Alt */
    int8_t  wheel;      /* Vertical scroll (+1 = up, -1 = down) */
} vos_event_t;

typedef struct {
    const char *platform_name;
    size_t psram_bytes;
    void *psram_base;
    int battery_percent;    /* 0..100, or -1 if unknown */
    bool battery_charging;
    uint8_t backlight;      /* 0..255 */
    uint16_t last_raw_key;  /* Last raw scancode for diagnostics */
} vos_hw_info_t;

/* Lifecycle */
bool hal_init(void);
void hal_shutdown(void);

/* Display */
vos_color_t *hal_framebuffer(void);
void hal_present(void);
void hal_set_backlight(uint8_t level);
uint8_t hal_get_backlight(void);

/* Input */
bool hal_poll_event(vos_event_t *evt);
void hal_get_pointer(int16_t *x, int16_t *y, bool *cursor_mode);
void hal_set_cursor_mode(bool enabled);

/* Timing */
uint32_t hal_millis(void);
void hal_sleep_ms(uint32_t ms);

/* Audio */
void hal_beep(uint32_t freq_hz, uint32_t duration_ms);
void hal_set_sound_enabled(bool enabled);
bool hal_get_sound_enabled(void);

/* Hardware telemetry & PSRAM */
void hal_get_hw_info(vos_hw_info_t *info);
void *hal_psram_alloc(size_t bytes);

#endif /* VOS_HAL_H */
