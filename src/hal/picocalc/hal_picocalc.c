#include "hal/hal.h"
#include "core/vos_bt_mouse.h"
#include "core/vos_log.h"
#include "core/vos_net.h"
#include "picocalc_pins.h"
#include "pico/stdlib.h"

#include <stdio.h>
#include <string.h>

/* Driver functions */
size_t picocalc_psram_init(void);
size_t picocalc_psram_size(void);
void  *picocalc_psram_base(void);
void  *picocalc_psram_alloc(size_t bytes);

void picocalc_display_init(void);
void picocalc_display_present(const vos_color_t *fb);

void picocalc_keyboard_init(void);
void picocalc_set_backlight(uint8_t level);
uint8_t picocalc_get_backlight(void);
bool picocalc_sync_backlight(void);
bool picocalc_keyboard_poll_raw(uint8_t *state, uint8_t *keycode);
bool picocalc_read_battery(int *percent, bool *charging);

void picocalc_audio_init(void);
void picocalc_audio_set_enabled(bool enabled);
bool picocalc_audio_get_enabled(void);
void picocalc_audio_beep(uint32_t freq_hz, uint32_t duration_ms);
void picocalc_audio_poll(void);

/* 320x320x2 = 204,800 bytes in fast internal SRAM for DMA display transfers */
static vos_color_t s_framebuffer[VOS_SCREEN_W * VOS_SCREEN_H];

static int16_t s_ptr_x = VOS_SCREEN_W / 2;
static int16_t s_ptr_y = VOS_SCREEN_H / 2;
static bool s_cursor_mode = true;
static uint8_t s_mods = 0;

static int s_bat_pct = -1;
static bool s_bat_chg = false;
static uint32_t s_last_bat_ms = 0;
static uint32_t s_last_kbd_poll_ms = 0;
static bool s_kbd_drain_active = false;
static uint16_t s_last_raw_key = 0;

/* Pending synthetic event (e.g., mouse-up after virtual click or BT button edge) */
static bool s_has_pending_evt = false;
static vos_event_t s_pending_evt;
static uint8_t s_bt_prev_buttons = 0;
static bool s_bt_was_connected = false;

static uint16_t map_picocalc_key(uint8_t code) {
    switch (code) {
        case 0x0D: return VOS_KEY_ENTER;
        case 0x0A: return VOS_KEY_ENTER;
        case 0x08: return VOS_KEY_BACKSPACE;
        case 0x09: return VOS_KEY_TAB;
        case 0x1B: return VOS_KEY_ESC;
        case 0xB1: return VOS_KEY_ESC;
        case 0xB4: return VOS_KEY_LEFT;
        case 0xB5: return VOS_KEY_UP;
        case 0xB6: return VOS_KEY_DOWN;
        case 0xB7: return VOS_KEY_RIGHT;
        case 0xD4: return VOS_KEY_DEL;
        case 0xD2: return VOS_KEY_HOME;
        case 0xD5: return VOS_KEY_END;
        case 0xD6: return VOS_KEY_PGUP;
        case 0xD7: return VOS_KEY_PGDN;
        default:   return code;
    }
}

bool hal_init(void) {
    /* Initialize 8MB QMI PSRAM BEFORE enabling USB/interrupts */
    size_t psram_sz = picocalc_psram_init();

    stdio_init_all();

    /* Initialize PicoCalc hardware */
    picocalc_display_init();
    picocalc_keyboard_init();
    picocalc_audio_init();

    picocalc_set_backlight(200);
    memset(s_framebuffer, 0, sizeof(s_framebuffer));
    picocalc_display_present(s_framebuffer);

    /* Initial battery sample */
    picocalc_read_battery(&s_bat_pct, &s_bat_chg);
    s_last_bat_ms = hal_millis();

    /* Initialize CYW43439 + BTstack dual-mode HID Mouse Host + Wi-Fi/NTP/AON RTC */
    vos_bt_mouse_init();
    vos_net_init();

    printf("V OS boot OK: PSRAM=%u bytes, bat=%d%%\n", (unsigned)psram_sz, s_bat_pct);

    /* Startup chime */
    picocalc_audio_beep(880, 45);
    return true;
}

void hal_shutdown(void) {
    /* Bare-metal firmware stays running */
}

vos_color_t *hal_framebuffer(void) {
    return s_framebuffer;
}

void hal_present(void) {
    picocalc_display_present(s_framebuffer);
}

void hal_set_backlight(uint8_t level) {
    picocalc_set_backlight(level);
}

uint8_t hal_get_backlight(void) {
    return picocalc_get_backlight();
}

bool hal_poll_event(vos_event_t *evt) {
    picocalc_audio_poll();

    uint32_t now = hal_millis();
    if (now - s_last_bat_ms >= 5000u) {
        s_last_bat_ms = now;
        picocalc_read_battery(&s_bat_pct, &s_bat_chg);
        picocalc_sync_backlight();
    }

    if (s_has_pending_evt) {
        *evt = s_pending_evt;
        s_has_pending_evt = false;
        return true;
    }

    /* Auto-switch keyboard to Key Mode when BT mouse connects, and back to Cursor Mode if it sleeps */
    bool bt_conn = (vos_bt_mouse_state() == VOS_BT_CONNECTED);
    if (bt_conn && !s_bt_was_connected) {
        s_cursor_mode = false;
        picocalc_audio_beep(1318, 30);
    } else if (!bt_conn && s_bt_was_connected) {
        s_cursor_mode = true;
    }
    s_bt_was_connected = bt_conn;

    /* Drain Bluetooth HID mouse movement, wheel & button edges */
    int16_t bdx = 0, bdy = 0;
    int8_t bwheel = 0;
    uint8_t bbtns = 0;
    if (vos_bt_mouse_poll_delta(&bdx, &bdy, &bwheel, &bbtns)) {
        if (bdx != 0 || bdy != 0) {
            int nx = (int)s_ptr_x + (int)bdx;
            int ny = (int)s_ptr_y + (int)bdy;
            if (nx < 0) nx = 0;
            if (nx >= VOS_SCREEN_W) nx = VOS_SCREEN_W - 1;
            if (ny < 0) ny = 0;
            if (ny >= VOS_SCREEN_H) ny = VOS_SCREEN_H - 1;
            s_ptr_x = (int16_t)nx;
            s_ptr_y = (int16_t)ny;
        }

        uint8_t changed = (uint8_t)(bbtns ^ s_bt_prev_buttons);
        s_bt_prev_buttons = bbtns;
        if (changed) {
            uint8_t btn_num = (changed & 0x01u) ? 1 : ((changed & 0x02u) ? 2 : 3);
            uint8_t bit = (uint8_t)(1u << (btn_num - 1));
            memset(evt, 0, sizeof(*evt));
            evt->type = (bbtns & bit) ? VOS_EVT_MOUSE_DOWN : VOS_EVT_MOUSE_UP;
            evt->x = s_ptr_x;
            evt->y = s_ptr_y;
            evt->button = btn_num;
            evt->mods = s_mods;
            if (bwheel != 0) {
                memset(&s_pending_evt, 0, sizeof(s_pending_evt));
                s_pending_evt.type = VOS_EVT_MOUSE_WHEEL;
                s_pending_evt.x = s_ptr_x;
                s_pending_evt.y = s_ptr_y;
                s_pending_evt.wheel = bwheel;
                s_pending_evt.mods = s_mods;
                s_has_pending_evt = true;
            }
            return true;
        }
        if (bwheel != 0) {
            memset(evt, 0, sizeof(*evt));
            evt->type = VOS_EVT_MOUSE_WHEEL;
            evt->x = s_ptr_x;
            evt->y = s_ptr_y;
            evt->wheel = bwheel;
            evt->mods = s_mods;
            return true;
        }
        if (bdx != 0 || bdy != 0) {
            memset(evt, 0, sizeof(*evt));
            evt->type = VOS_EVT_MOUSE_MOVE;
            evt->x = s_ptr_x;
            evt->y = s_ptr_y;
            evt->button = (bbtns & 0x01u) ? 1 : 0;
            evt->mods = s_mods;
            return true;
        }
    }

    /* Pace I2C1 polls to 50 ms (matching KEYBOARD_POLL_MS in working southbridge driver)
     * so the STM32 Southbridge is not starved of CPU time to scan its key matrix.
     * Once a key is dequeued, immediately drain any remaining FIFO entries. */
    if (!s_kbd_drain_active && (now - s_last_kbd_poll_ms < 50u)) {
        return false;
    }
    s_last_kbd_poll_ms = now;

    uint8_t state = 0;
    uint8_t code = 0;
    if (!picocalc_keyboard_poll_raw(&state, &code)) {
        s_kbd_drain_active = false;
        return false;
    }
    s_kbd_drain_active = true;

    s_last_raw_key = (uint16_t)(((uint16_t)state << 8) | code);

    /* Track PicoCalc modifier keys (Left/Right Shift 0xA2/0xA3, Ctrl 0xA5, Alt 0xA1) */
    bool is_down = (state == 1 || state == 2); /* 1=pressed, 2=hold, 3=released */
    if (code == 0xA2 || code == 0xA3) {
        if (is_down) s_mods |= 0x01u; else s_mods &= (uint8_t)~0x01u;
        return false;
    }
    if (code == 0xA5) {
        if (is_down) s_mods |= 0x02u; else s_mods &= (uint8_t)~0x02u;
        return false;
    }
    if (code == 0xA1) {
        if (is_down) s_mods |= 0x04u; else s_mods &= (uint8_t)~0x04u;
        return false;
    }
    if (code == 0xC1) {
        /* Caps Lock handled internally by Southbridge */
        return false;
    }

    /* Apply Shift uppercase for letters (matches working keyboard.c) */
    if ((s_mods & 0x01u) && code >= 'a' && code <= 'z') {
        code = (uint8_t)(code - 'a' + 'A');
    }

    uint16_t key = map_picocalc_key(code);
    if (state == 1 && code >= 0x80u && code <= 0x9Fu) {
        vos_log("KEY", "fn=0x%02X mods=0x%X", (unsigned)code, (unsigned)s_mods);
    }

    /* F1 toggles virtual mouse cursor mode for mouse-like navigation without BT mouse */
    if (key == VOS_KEY_F1 && state == 1) {
        s_cursor_mode = !s_cursor_mode;
        picocalc_audio_beep(s_cursor_mode ? 1046 : 659, 25);
        return false;
    }

    /* Virtual mouse controls when cursor mode is active */
    if (s_cursor_mode && is_down) {
        int step = (s_mods & 0x01u) ? 16 : 6;
        if (key == VOS_KEY_LEFT || key == VOS_KEY_RIGHT || key == VOS_KEY_UP || key == VOS_KEY_DOWN) {
            if (key == VOS_KEY_LEFT)  s_ptr_x -= step;
            if (key == VOS_KEY_RIGHT) s_ptr_x += step;
            if (key == VOS_KEY_UP)    s_ptr_y -= step;
            if (key == VOS_KEY_DOWN)  s_ptr_y += step;
            if (s_ptr_x < 0) s_ptr_x = 0;
            if (s_ptr_x >= VOS_SCREEN_W) s_ptr_x = VOS_SCREEN_W - 1;
            if (s_ptr_y < 0) s_ptr_y = 0;
            if (s_ptr_y >= VOS_SCREEN_H) s_ptr_y = VOS_SCREEN_H - 1;

            memset(evt, 0, sizeof(*evt));
            evt->type = VOS_EVT_MOUSE_MOVE;
            evt->x = s_ptr_x;
            evt->y = s_ptr_y;
            evt->mods = s_mods;
            return true;
        }
        if ((key == VOS_KEY_ENTER || key == ' ') && state == 1) {
            uint8_t btn = (key == VOS_KEY_ENTER) ? 1 : 2;
            memset(evt, 0, sizeof(*evt));
            evt->type = VOS_EVT_MOUSE_DOWN;
            evt->x = s_ptr_x;
            evt->y = s_ptr_y;
            evt->button = btn;
            evt->mods = s_mods;

            s_pending_evt = *evt;
            s_pending_evt.type = VOS_EVT_MOUSE_UP;
            s_has_pending_evt = true;
            return true;
        }
    }

    memset(evt, 0, sizeof(*evt));
    evt->type = is_down ? VOS_EVT_KEY_DOWN : VOS_EVT_KEY_UP;
    evt->key = key;
    evt->x = s_ptr_x;
    evt->y = s_ptr_y;
    evt->mods = s_mods;
    return true;
}

void hal_get_pointer(int16_t *x, int16_t *y, bool *cursor_mode) {
    if (x) *x = s_ptr_x;
    if (y) *y = s_ptr_y;
    if (cursor_mode) *cursor_mode = s_cursor_mode;
}

void hal_set_cursor_mode(bool enabled) {
    s_cursor_mode = enabled;
}

uint32_t hal_millis(void) {
    return to_ms_since_boot(get_absolute_time());
}

void hal_sleep_ms(uint32_t ms) {
    sleep_ms(ms);
}

void hal_beep(uint32_t freq_hz, uint32_t duration_ms) {
    picocalc_audio_beep(freq_hz, duration_ms);
}

void hal_set_sound_enabled(bool enabled) {
    picocalc_audio_set_enabled(enabled);
}

bool hal_get_sound_enabled(void) {
    return picocalc_audio_get_enabled();
}

void hal_get_hw_info(vos_hw_info_t *info) {
    if (!info) return;
    info->platform_name    = "PicoCalc (Pimoroni Pico Plus 2 W / RP2350B)";
    info->psram_bytes      = picocalc_psram_size();
    info->psram_base       = picocalc_psram_base();
    info->battery_percent  = s_bat_pct;
    info->battery_charging = s_bat_chg;
    info->backlight        = picocalc_get_backlight();
    info->last_raw_key     = s_last_raw_key;
}

void *hal_psram_alloc(size_t bytes) {
    return picocalc_psram_alloc(bytes);
}
