#include "apps/apps.h"
#include "core/vos_config.h"
#include "gui/gfx.h"

#include <stdio.h>

static char s_save_status[28] = "";

static void persist_current_settings(void) {
    vos_config_t cfg;
    (void)vos_config_load(&cfg);
    cfg.theme_index   = wm_get_theme_index();
    cfg.backlight     = hal_get_backlight();
    cfg.sound_enabled = hal_get_sound_enabled();
    bool cm = false;
    hal_get_pointer(NULL, NULL, &cm);
    cfg.cursor_mode   = cm;

    if (vos_config_save(&cfg) == VOS_FS_OK) {
        snprintf(s_save_status, sizeof(s_save_status), "Saved /System/config.ini");
    } else {
        snprintf(s_save_status, sizeof(s_save_status), "RAM only (no SD)");
    }
}

static void settings_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win; (void)ch;
    int16_t x = (int16_t)(cx + 8);
    int16_t y = (int16_t)(cy + 8);

    gfx_text(x, y, "Desktop Theme:", th->text);
    y = (int16_t)(y + 13);

    int cur = wm_get_theme_index();
    int16_t bw = (int16_t)((cw - 20) / 2);
    for (int i = 0; i < VOS_THEME_COUNT; i++) {
        vos_theme_t p = vos_get_theme_preset(i);
        int16_t bx = (int16_t)(x + (i % 2) * (bw + 4));
        int16_t by = (int16_t)(y + (i / 2) * 24);
        gfx_button(bx, by, bw, 20, p.name, th, cur == i, cur == i);
    }
    y = (int16_t)(y + 54);

    /* Backlight */
    char lbl[32];
    snprintf(lbl, sizeof(lbl), "Backlight: %u / 255", (unsigned)hal_get_backlight());
    gfx_text(x, y, lbl, th->text);
    y = (int16_t)(y + 12);
    gfx_button(x, y, 44, 20, "Dim", th, false, false);
    gfx_panel_sunken((int16_t)(x + 50), (int16_t)(y + 4), 90, 12, th, th->field_bg);
    int16_t fill_w = (int16_t)(((uint32_t)hal_get_backlight() * 86u) / 255u);
    gfx_fill_rect((int16_t)(x + 52), (int16_t)(y + 6), fill_w, 8, th->accent);
    gfx_button((int16_t)(x + 146), y, 54, 20, "Bright", th, false, false);
    y = (int16_t)(y + 28);

    /* Audio & Cursor Mode toggles */
    bool snd = hal_get_sound_enabled();
    gfx_button(x, y, 96, 20, snd ? "Sound: ON" : "Sound: OFF", th, snd, snd);

    bool cm = false;
    hal_get_pointer(NULL, NULL, &cm);
    gfx_button((int16_t)(x + 104), y, 96, 20, cm ? "Mode: CUR" : "Mode: KEY", th, cm, false);

    if (s_save_status[0]) {
        gfx_text(x, (int16_t)(y + 24), s_save_status, th->text_dim);
    }
}

static void settings_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win; (void)ch;
    if (evt->type != VOS_EVT_MOUSE_DOWN || evt->button != 1) return;

    int16_t x = (int16_t)(cx + 8);
    int16_t y = (int16_t)(cy + 21);
    int16_t bw = (int16_t)((cw - 20) / 2);

    for (int i = 0; i < VOS_THEME_COUNT; i++) {
        vos_rect_t r = { (int16_t)(x + (i % 2) * (bw + 4)), (int16_t)(y + (i / 2) * 24), bw, 20 };
        if (vos_rect_contains(r, evt->x, evt->y)) {
            wm_set_theme(i);
            persist_current_settings();
            hal_beep(1046, 20);
            return;
        }
    }

    int16_t by = (int16_t)(y + 54 + 12);
    vos_rect_t r_dim = { x, by, 44, 20 };
    vos_rect_t r_brt = { (int16_t)(x + 146), by, 54, 20 };
    if (vos_rect_contains(r_dim, evt->x, evt->y)) {
        int bl = (int)hal_get_backlight() - 32;
        if (bl < 20) bl = 20;
        hal_set_backlight((uint8_t)bl);
        persist_current_settings();
        hal_beep(660, 15);
        return;
    }
    if (vos_rect_contains(r_brt, evt->x, evt->y)) {
        int bl = (int)hal_get_backlight() + 32;
        if (bl > 255) bl = 255;
        hal_set_backlight((uint8_t)bl);
        persist_current_settings();
        hal_beep(880, 15);
        return;
    }

    int16_t ty = (int16_t)(by + 28);
    vos_rect_t r_snd = { x, ty, 96, 20 };
    vos_rect_t r_cur = { (int16_t)(x + 104), ty, 96, 20 };
    if (vos_rect_contains(r_snd, evt->x, evt->y)) {
        bool next = !hal_get_sound_enabled();
        hal_set_sound_enabled(next);
        persist_current_settings();
        if (next) hal_beep(988, 25);
        return;
    }
    if (vos_rect_contains(r_cur, evt->x, evt->y)) {
        bool cm = false;
        hal_get_pointer(NULL, NULL, &cm);
        hal_set_cursor_mode(!cm);
        persist_current_settings();
        hal_beep(784, 18);
    }
}

static const vos_app_desc_t s_settings_app = {
    .id          = "settings",
    .name        = "Settings",
    .short_label = "Config",
    .category    = VOS_CAT_SYSTEM,
    .default_w   = 224,
    .default_h   = 180,
    .on_open     = NULL,
    .on_close    = NULL,
    .on_draw     = settings_draw,
    .on_event    = settings_event
};

const vos_app_desc_t *app_settings_desc(void) {
    return &s_settings_app;
}
