#include "apps/apps.h"
#include "core/vos_fs.h"
#include "core/vos_net.h"
#include "gui/gfx.h"

#include <stdio.h>

static void sysinfo_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win; (void)ch;
    vos_hw_info_t hw;
    hal_get_hw_info(&hw);

    int16_t x = (int16_t)(cx + 6);
    int16_t y = (int16_t)(cy + 6);
    char line[48];

    gfx_text(x, y, "V OS Clone  v0.1", th->accent);
    y = (int16_t)(y + 14);
    gfx_hline(x, y, (int16_t)(cw - 12), th->border_dark);
    y = (int16_t)(y + 6);

    snprintf(line, sizeof(line), "Target: %.22s", hw.platform_name);
    gfx_text(x, y, line, th->text);
    y = (int16_t)(y + 13);

    if (hw.psram_bytes >= 1024u * 1024u) {
        snprintf(line, sizeof(line), "PSRAM : %u MB OK", (unsigned)(hw.psram_bytes / (1024u * 1024u)));
    } else if (hw.psram_bytes > 0) {
        snprintf(line, sizeof(line), "PSRAM : %u KB OK", (unsigned)(hw.psram_bytes / 1024u));
    } else {
        snprintf(line, sizeof(line), "PSRAM : Not detected");
    }
    gfx_text(x, y, line, th->text);
    y = (int16_t)(y + 13);

    if (hw.battery_percent >= 0) {
        snprintf(line, sizeof(line), "Batt  : %d%% %s", hw.battery_percent, hw.battery_charging ? "(CHG)" : "");
    } else {
        snprintf(line, sizeof(line), "Batt  : N/A (USB)");
    }
    gfx_text(x, y, line, th->text);
    y = (int16_t)(y + 13);

    snprintf(line, sizeof(line), "Screen: %dx%d  SD:%s", VOS_SCREEN_W, VOS_SCREEN_H,
             vos_fs_is_mounted() ? "OK" : "None");
    gfx_text(x, y, line, th->text);
    y = (int16_t)(y + 13);

    snprintf(line, sizeof(line), "KeyRaw: 0x%04X  BL:%u", (unsigned)hw.last_raw_key, (unsigned)hw.backlight);
    gfx_text(x, y, line, th->text);
    y = (int16_t)(y + 13);

    vos_datetime_t dt;
    if (vos_time_get_local(&dt)) {
        snprintf(line, sizeof(line), "RTC   : %04d-%02d-%02d %02d:%02d",
                 dt.year, dt.month, dt.day, dt.hour, dt.min);
        gfx_text(x, y, line, th->accent);
    } else {
        snprintf(line, sizeof(line), "Uptime: %u s (no NTP)", (unsigned)(hal_millis() / 1000u));
        gfx_text(x, y, line, th->text_dim);
    }
    y = (int16_t)(y + 13);

    snprintf(line, sizeof(line), "Wi-Fi : %.20s", vos_net_status_text());
    gfx_text(x, y, line, vos_net_wifi_state() == VOS_WIFI_CONNECTED ? th->accent : th->text_dim);
    y = (int16_t)(y + 15);

    /* Quick hardware test buttons */
    gfx_button(x, y, 64, 20, "Beep", th, false, false);
    gfx_button((int16_t)(x + 70), y, 52, 20, "BL -", th, false, false);
    gfx_button((int16_t)(x + 128), y, 52, 20, "BL +", th, false, false);

    y = (int16_t)(y + 26);
    gfx_text(x, y, "F1:Cursor  F2:Apps", th->text_dim);
}

static void sysinfo_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win; (void)cw; (void)ch;
    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        int16_t x = (int16_t)(cx + 6);
        int16_t by = (int16_t)(cy + 6 + 14 + 6 + 13 * 6 + 15);
        vos_rect_t r_beep = { x, by, 64, 20 };
        vos_rect_t r_blm  = { (int16_t)(x + 70), by, 52, 20 };
        vos_rect_t r_blp  = { (int16_t)(x + 128), by, 52, 20 };
        if (vos_rect_contains(r_beep, evt->x, evt->y)) {
            hal_beep(1046, 90);
        } else if (vos_rect_contains(r_blm, evt->x, evt->y)) {
            int bl = (int)hal_get_backlight() - 25;
            if (bl < 20) bl = 20;
            hal_set_backlight((uint8_t)bl);
            hal_beep(660, 20);
        } else if (vos_rect_contains(r_blp, evt->x, evt->y)) {
            int bl = (int)hal_get_backlight() + 25;
            if (bl > 255) bl = 255;
            hal_set_backlight((uint8_t)bl);
            hal_beep(880, 20);
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == 'b' || evt->key == 'B') {
            hal_beep(1046, 90);
        } else if (evt->key == '-' || evt->key == '_') {
            int bl = (int)hal_get_backlight() - 25;
            if (bl < 20) bl = 20;
            hal_set_backlight((uint8_t)bl);
        } else if (evt->key == '+' || evt->key == '=') {
            int bl = (int)hal_get_backlight() + 25;
            if (bl > 255) bl = 255;
            hal_set_backlight((uint8_t)bl);
        }
    }
}

static const vos_app_desc_t s_sysinfo_app = {
    .id          = "sysinfo",
    .name        = "System Info",
    .short_label = "SysInfo",
    .category    = VOS_CAT_SYSTEM,
    .default_w   = 236,
    .default_h   = 200,
    .on_open     = NULL,
    .on_close    = NULL,
    .on_draw     = sysinfo_draw,
    .on_event    = sysinfo_event
};

const vos_app_desc_t *app_sysinfo_desc(void) {
    return &s_sysinfo_app;
}
