#include "apps/apps.h"
#include "core/vos_bt_mouse.h"
#include "core/vos_config.h"
#include "gui/gfx.h"

#include <stdio.h>
#include <string.h>

static int s_tab = 0; /* 0 = General, 1 = BT Mouse */
static int s_bt_sel = 0;
static char s_save_status[32] = "";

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

static void draw_general_tab(int16_t cx, int16_t cy, int16_t cw, const vos_theme_t *th) {
    int16_t x = (int16_t)(cx + 8);
    int16_t y = (int16_t)(cy + 26);

    gfx_text(x, y, "Desktop Theme:", th->text);
    y = (int16_t)(y + 12);

    int cur = wm_get_theme_index();
    int16_t bw = (int16_t)((cw - 20) / 2);
    for (int i = 0; i < VOS_THEME_COUNT; i++) {
        vos_theme_t p = vos_get_theme_preset(i);
        int16_t bx = (int16_t)(x + (i % 2) * (bw + 4));
        int16_t by = (int16_t)(y + (i / 2) * 22);
        gfx_button(bx, by, bw, 19, p.name, th, cur == i, cur == i);
    }
    y = (int16_t)(y + 48);

    char lbl[32];
    snprintf(lbl, sizeof(lbl), "Backlight: %u / 255", (unsigned)hal_get_backlight());
    gfx_text(x, y, lbl, th->text);
    y = (int16_t)(y + 11);
    gfx_button(x, y, 42, 19, "Dim", th, false, false);
    gfx_panel_sunken((int16_t)(x + 48), (int16_t)(y + 4), 106, 11, th, th->field_bg);
    int16_t fill_w = (int16_t)(((uint32_t)hal_get_backlight() * 102u) / 255u);
    gfx_fill_rect((int16_t)(x + 50), (int16_t)(y + 6), fill_w, 7, th->accent);
    gfx_button((int16_t)(x + 160), y, 52, 19, "Bright", th, false, false);
    y = (int16_t)(y + 25);

    bool snd = hal_get_sound_enabled();
    gfx_button(x, y, 102, 19, snd ? "Sound: ON" : "Sound: OFF", th, snd, snd);

    bool cm = false;
    hal_get_pointer(NULL, NULL, &cm);
    gfx_button((int16_t)(x + 110), y, 102, 19, cm ? "Mode: CUR" : "Mode: KEY", th, cm, false);

    if (s_save_status[0]) {
        gfx_text(x, (int16_t)(y + 23), s_save_status, th->text_dim);
    }
}

static void draw_bt_tab(int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    int16_t x = (int16_t)(cx + 6);
    int16_t y = (int16_t)(cy + 25);

    vos_bt_state_t st = vos_bt_mouse_state();
    char line[44];
    snprintf(line, sizeof(line), "Status: %.24s", vos_bt_mouse_status_text());
    gfx_text(x, y, line, st == VOS_BT_CONNECTED ? th->accent : th->text);
    y = (int16_t)(y + 12);

    char bname[32], baddr[20];
    if (vos_bt_mouse_bonded_info(bname, sizeof(bname), baddr, sizeof(baddr))) {
        snprintf(line, sizeof(line), "Bound : %.18s", bname);
    } else {
        snprintf(line, sizeof(line), "Bound : (none)");
    }
    gfx_text(x, y, line, th->text_dim);
    y = (int16_t)(y + 13);

    /* Action buttons */
    bool scanning = (st == VOS_BT_SCANNING);
    gfx_button(x, y, 54, 18, scanning ? "Stop" : "Scan", th, scanning, scanning);
    gfx_button((int16_t)(x + 58), y, 54, 18, "Bind", th, false, false);
    gfx_button((int16_t)(x + 116), y, 60, 18, "Forget", th, false, false);
    y = (int16_t)(y + 22);

    /* Discovered devices list */
    int16_t lw = (int16_t)(cw - 12);
    int16_t lh = (int16_t)(cy + ch - y - 14);
    if (lh < 36) lh = 36;
    gfx_panel_sunken(x, y, lw, lh, th, th->field_bg);

    vos_bt_dev_t devs[VOS_BT_MAX_FOUND];
    int count = vos_bt_mouse_get_found(devs, VOS_BT_MAX_FOUND);
    if (s_bt_sel >= count) s_bt_sel = count > 0 ? count - 1 : 0;
    if (s_bt_sel < 0) s_bt_sel = 0;

    if (count == 0) {
        gfx_text_centered(x, (int16_t)(y + 12), lw, 14,
                          scanning ? "Put mouse in pair mode..." : "Click Scan (or press S)",
                          th->text_dim);
    } else {
        int max_rows = (lh - 4) / 14;
        for (int i = 0; i < count && i < max_rows; i++) {
            int16_t ry = (int16_t)(y + 2 + i * 14);
            bool sel = (i == s_bt_sel);
            if (sel) {
                gfx_fill_rect((int16_t)(x + 2), ry, (int16_t)(lw - 4), 14, th->accent);
            }
            snprintf(line, sizeof(line), "[%s] %.18s", devs[i].is_classic ? "BT" : "LE", devs[i].name);
            gfx_text((int16_t)(x + 4), (int16_t)(ry + 3), line, sel ? th->title_text : th->field_text);
        }
    }

    gfx_text(x, (int16_t)(cy + ch - 11), "S:Scan  Enter:Bind  F:Forget", th->text_dim);
}

static void settings_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win;
    /* Top tab bar */
    gfx_button((int16_t)(cx + 6),  (int16_t)(cy + 3), 80, 17, "General",  th, s_tab == 0, s_tab == 0);
    gfx_button((int16_t)(cx + 90), (int16_t)(cy + 3), 90, 17, "BT Mouse", th, s_tab == 1, s_tab == 1);
    gfx_hline((int16_t)(cx + 4), (int16_t)(cy + 21), (int16_t)(cw - 8), th->border_dark);

    if (s_tab == 0) {
        draw_general_tab(cx, cy, cw, th);
    } else {
        draw_bt_tab(cx, cy, cw, ch, th);
    }
}

static void settings_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win;
    if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_TAB) {
            s_tab = 1 - s_tab;
            hal_beep(880, 15);
            return;
        }
        if (s_tab == 1) {
            vos_bt_dev_t devs[VOS_BT_MAX_FOUND];
            int count = vos_bt_mouse_get_found(devs, VOS_BT_MAX_FOUND);
            if (evt->key == 's' || evt->key == 'S') {
                if (vos_bt_mouse_state() == VOS_BT_SCANNING) vos_bt_mouse_stop_scan();
                else vos_bt_mouse_start_scan();
                hal_beep(980, 18);
            } else if (evt->key == 'f' || evt->key == 'F') {
                vos_bt_mouse_forget();
                hal_beep(520, 25);
            } else if (evt->key == VOS_KEY_UP && s_bt_sel > 0) {
                s_bt_sel--;
            } else if (evt->key == VOS_KEY_DOWN && s_bt_sel + 1 < count) {
                s_bt_sel++;
            } else if (evt->key == VOS_KEY_ENTER && count > 0) {
                vos_bt_mouse_connect(s_bt_sel);
                hal_beep(1175, 22);
            }
        }
        return;
    }

    if (evt->type != VOS_EVT_MOUSE_DOWN || evt->button != 1) return;

    /* Tab clicks */
    vos_rect_t r_t0 = { (int16_t)(cx + 6),  (int16_t)(cy + 3), 80, 17 };
    vos_rect_t r_t1 = { (int16_t)(cx + 90), (int16_t)(cy + 3), 90, 17 };
    if (vos_rect_contains(r_t0, evt->x, evt->y)) { s_tab = 0; hal_beep(880, 12); return; }
    if (vos_rect_contains(r_t1, evt->x, evt->y)) { s_tab = 1; hal_beep(880, 12); return; }

    if (s_tab == 0) {
        int16_t x = (int16_t)(cx + 8);
        int16_t y = (int16_t)(cy + 38);
        int16_t bw = (int16_t)((cw - 20) / 2);

        for (int i = 0; i < VOS_THEME_COUNT; i++) {
            vos_rect_t r = { (int16_t)(x + (i % 2) * (bw + 4)), (int16_t)(y + (i / 2) * 22), bw, 19 };
            if (vos_rect_contains(r, evt->x, evt->y)) {
                wm_set_theme(i);
                persist_current_settings();
                hal_beep(1046, 20);
                return;
            }
        }

        int16_t by = (int16_t)(y + 48 + 11);
        vos_rect_t r_dim = { x, by, 42, 19 };
        vos_rect_t r_brt = { (int16_t)(x + 160), by, 52, 19 };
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

        int16_t ty = (int16_t)(by + 25);
        vos_rect_t r_snd = { x, ty, 102, 19 };
        vos_rect_t r_cur = { (int16_t)(x + 110), ty, 102, 19 };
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
    } else {
        int16_t x = (int16_t)(cx + 6);
        int16_t by = (int16_t)(cy + 50);
        vos_rect_t r_scan = { x, by, 54, 18 };
        vos_rect_t r_bind = { (int16_t)(x + 58), by, 54, 18 };
        vos_rect_t r_fgt  = { (int16_t)(x + 116), by, 60, 18 };

        if (vos_rect_contains(r_scan, evt->x, evt->y)) {
            if (vos_bt_mouse_state() == VOS_BT_SCANNING) vos_bt_mouse_stop_scan();
            else vos_bt_mouse_start_scan();
            hal_beep(980, 18);
            return;
        }
        if (vos_rect_contains(r_bind, evt->x, evt->y)) {
            vos_bt_mouse_connect(s_bt_sel);
            hal_beep(1175, 22);
            return;
        }
        if (vos_rect_contains(r_fgt, evt->x, evt->y)) {
            vos_bt_mouse_forget();
            hal_beep(520, 25);
            return;
        }

        int16_t ly = (int16_t)(by + 22);
        int16_t lw = (int16_t)(cw - 12);
        int16_t lh = (int16_t)(cy + ch - ly - 14);
        vos_rect_t r_list = { x, ly, lw, lh };
        if (vos_rect_contains(r_list, evt->x, evt->y)) {
            vos_bt_dev_t devs[VOS_BT_MAX_FOUND];
            int count = vos_bt_mouse_get_found(devs, VOS_BT_MAX_FOUND);
            int row = (evt->y - (ly + 2)) / 14;
            if (row >= 0 && row < count) {
                if (row == s_bt_sel) {
                    vos_bt_mouse_connect(row);
                    hal_beep(1175, 22);
                } else {
                    s_bt_sel = row;
                }
            }
        }
    }
}

void app_settings_open_bt_tab(void) {
    s_tab = 1;
}

static const vos_app_desc_t s_settings_app = {
    .id          = "settings",
    .name        = "Settings",
    .short_label = "Config",
    .category    = VOS_CAT_SYSTEM,
    .default_w   = 236,
    .default_h   = 196,
    .on_open     = NULL,
    .on_close    = NULL,
    .on_draw     = settings_draw,
    .on_event    = settings_event
};

const vos_app_desc_t *app_settings_desc(void) {
    return &s_settings_app;
}
