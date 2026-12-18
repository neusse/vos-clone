#include "apps/apps.h"
#include "core/vos_bt_mouse.h"
#include "core/vos_config.h"
#include "core/vos_log.h"
#include "core/vos_net.h"
#include "gui/gfx.h"

#include <stdio.h>
#include <string.h>

static int s_tab = 0; /* 0 = General, 1 = BT Mouse, 2 = Wi-Fi / Time */
static int s_bt_sel = 0;
static int s_wifi_sel = 0;
static int s_wifi_field = 0; /* 0 = list/actions, 1 = SSID, 2 = Pass */
static char s_wifi_ssid[64] = "";
static char s_wifi_pass[64] = "";
static bool s_wifi_loaded = false;
static char s_save_status[32] = "";

static void ensure_wifi_fields_loaded(void) {
    if (s_wifi_loaded) return;
    vos_config_t cfg;
    (void)vos_config_load(&cfg);
    snprintf(s_wifi_ssid, sizeof(s_wifi_ssid), "%s", cfg.wifi_ssid);
    snprintf(s_wifi_pass, sizeof(s_wifi_pass), "%s", cfg.wifi_pass);
    s_wifi_loaded = true;
}

static void persist_current_settings(void) {
    ensure_wifi_fields_loaded();
    vos_config_t cfg;
    (void)vos_config_load(&cfg);
    cfg.theme_index     = wm_get_theme_index();
    cfg.backlight       = hal_get_backlight();
    cfg.sound_enabled   = hal_get_sound_enabled();
    bool cm = false;
    hal_get_pointer(NULL, NULL, &cm);
    cfg.cursor_mode     = cm;
    snprintf(cfg.wifi_ssid, sizeof(cfg.wifi_ssid), "%s", s_wifi_ssid);
    snprintf(cfg.wifi_pass, sizeof(cfg.wifi_pass), "%s", s_wifi_pass);
    cfg.tz_offset_hours = vos_net_get_tz_offset();
    cfg.clock_24h       = vos_net_get_clock_24h();
    cfg.usb_log         = vos_log_is_enabled();
    snprintf(cfg.ntp_server, sizeof(cfg.ntp_server), "%s", vos_net_get_ntp_server());

    if (vos_config_save(&cfg) == VOS_FS_OK) {
        snprintf(s_save_status, sizeof(s_save_status), "Saved /System/config.ini");
    } else {
        snprintf(s_save_status, sizeof(s_save_status), "RAM only (no SD)");
    }
}

static void wifi_join_and_save(void) {
    if (!s_wifi_ssid[0]) {
        hal_beep(260, 30);
        return;
    }
    persist_current_settings();
    vos_net_connect(s_wifi_ssid, s_wifi_pass);
    s_wifi_field = 0;
    hal_beep(1175, 22);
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
    y = (int16_t)(y + 23);

    bool ulog = vos_log_is_enabled();
    gfx_button(x, y, 212, 19, ulog ? "USB Debug Log: ON" : "USB Debug Log: OFF", th, ulog, ulog);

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

    bool scanning = (st == VOS_BT_SCANNING);
    gfx_button(x, y, 54, 18, scanning ? "Stop" : "Scan", th, scanning, scanning);
    gfx_button((int16_t)(x + 58), y, 54, 18, "Bind", th, false, false);
    gfx_button((int16_t)(x + 116), y, 60, 18, "Forget", th, false, false);
    y = (int16_t)(y + 22);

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

static void draw_wifi_tab(int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    ensure_wifi_fields_loaded();
    int16_t x = (int16_t)(cx + 6);
    int16_t y = (int16_t)(cy + 24);
    char line[48];

    vos_wifi_state_t wst = vos_net_wifi_state();
    vos_color_t wcol = (wst == VOS_WIFI_CONNECTED) ? th->accent
                     : ((wst == VOS_WIFI_ERROR) ? th->danger : th->text);
    snprintf(line, sizeof(line), "WiFi: %.22s", vos_net_status_text());
    gfx_text(x, y, line, wcol);
    y = (int16_t)(y + 11);

    vos_datetime_t dt;
    if (vos_time_get_local(&dt)) {
        snprintf(line, sizeof(line), "RTC : %04d-%02d-%02d %02d:%02d:%02d",
                 dt.year, dt.month, dt.day, dt.hour, dt.min, dt.sec);
        gfx_text(x, y, line, th->accent);
    } else {
        snprintf(line, sizeof(line), "NTP : %.22s", vos_net_ntp_status_text());
        gfx_text(x, y, line, th->text_dim);
    }
    y = (int16_t)(y + 12);

    /* Action buttons */
    bool scanning = (wst == VOS_WIFI_SCANNING);
    bool syncing  = (vos_net_ntp_state() == VOS_NTP_SYNCING);
    gfx_button(x,                  y, 44, 17, "Scan", th, scanning, scanning);
    gfx_button((int16_t)(x + 47),  y, 44, 17, "Join", th, false, true);
    gfx_button((int16_t)(x + 94),  y, 68, 17, "Sync NTP", th, syncing, syncing);
    gfx_button((int16_t)(x + 165), y, 48, 17, "Disc", th, false, false);
    y = (int16_t)(y + 20);

    /* SSID field */
    int16_t fw = (int16_t)(cw - 56);
    gfx_text(x, (int16_t)(y + 4), "SSID:", th->text);
    gfx_panel_sunken((int16_t)(x + 42), y, fw, 15, th, th->field_bg);
    if (s_wifi_field == 1) {
        gfx_draw_rect((int16_t)(x + 42), y, fw, 15, th->accent);
    }
    char disp[24];
    snprintf(disp, sizeof(disp), "%.20s", s_wifi_ssid);
    gfx_text((int16_t)(x + 46), (int16_t)(y + 4), disp, th->field_text);
    if (s_wifi_field == 1 && (((hal_millis() / 450u) & 1u) == 0)) {
        int16_t caret_x = (int16_t)(x + 46 + (int)strlen(disp) * 8);
        if (caret_x < x + 42 + fw - 4) gfx_fill_rect(caret_x, (int16_t)(y + 3), 2, 9, th->accent);
    }
    y = (int16_t)(y + 17);

    /* Password field (masked) */
    gfx_text(x, (int16_t)(y + 4), "Pass:", th->text);
    gfx_panel_sunken((int16_t)(x + 42), y, fw, 15, th, th->field_bg);
    if (s_wifi_field == 2) {
        gfx_draw_rect((int16_t)(x + 42), y, fw, 15, th->accent);
    }
    size_t plen = strlen(s_wifi_pass);
    size_t stars = plen > 20 ? 20 : plen;
    memset(disp, '*', stars);
    disp[stars] = '\0';
    gfx_text((int16_t)(x + 46), (int16_t)(y + 4), disp, th->field_text);
    if (s_wifi_field == 2 && (((hal_millis() / 450u) & 1u) == 0)) {
        int16_t caret_x = (int16_t)(x + 46 + (int)stars * 8);
        if (caret_x < x + 42 + fw - 4) gfx_fill_rect(caret_x, (int16_t)(y + 3), 2, 9, th->accent);
    }
    y = (int16_t)(y + 18);

    /* Timezone & 24h toggle */
    int tz = (int)vos_net_get_tz_offset();
    snprintf(line, sizeof(line), "TZ: UTC%+d", tz);
    gfx_text(x, (int16_t)(y + 4), line, th->text);
    gfx_button((int16_t)(x + 86),  y, 24, 16, "-", th, false, false);
    gfx_button((int16_t)(x + 113), y, 24, 16, "+", th, false, false);
    gfx_button((int16_t)(x + 144), y, 68, 16, vos_net_get_clock_24h() ? "Clk: 24h" : "Clk: 12h", th, false, false);
    y = (int16_t)(y + 20);

    /* Discovered Wi-Fi AP list */
    int16_t lw = (int16_t)(cw - 12);
    int16_t lh = (int16_t)(cy + ch - y - 13);
    if (lh < 32) lh = 32;
    gfx_panel_sunken(x, y, lw, lh, th, th->field_bg);

    vos_wifi_ap_t aps[VOS_WIFI_MAX_APS];
    int count = vos_net_get_scan_results(aps, VOS_WIFI_MAX_APS);
    if (s_wifi_sel >= count) s_wifi_sel = count > 0 ? count - 1 : 0;
    if (s_wifi_sel < 0) s_wifi_sel = 0;

    if (count == 0) {
        gfx_text_centered(x, (int16_t)(y + 10), lw, 14,
                          scanning ? "Scanning 2.4GHz Wi-Fi..." : "Click Scan (or press S)",
                          th->text_dim);
    } else {
        int max_rows = (lh - 4) / 13;
        for (int i = 0; i < count && i < max_rows; i++) {
            int16_t ry = (int16_t)(y + 2 + i * 13);
            bool sel = (i == s_wifi_sel && s_wifi_field == 0);
            if (sel) {
                gfx_fill_rect((int16_t)(x + 2), ry, (int16_t)(lw - 4), 13, th->accent);
            }
            snprintf(line, sizeof(line), "%-16.16s %4d", aps[i].ssid, (int)aps[i].rssi);
            gfx_text((int16_t)(x + 4), (int16_t)(ry + 2), line, sel ? th->title_text : th->field_text);
        }
    }

    gfx_text(x, (int16_t)(cy + ch - 10), "S:Scan N:Sync Ent:Join", th->text_dim);
}

static void settings_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win;
    /* Top 3-tab bar */
    gfx_button((int16_t)(cx + 4),   (int16_t)(cy + 3), 68, 17, "General",  th, s_tab == 0, s_tab == 0);
    gfx_button((int16_t)(cx + 75),  (int16_t)(cy + 3), 76, 17, "BT Mouse", th, s_tab == 1, s_tab == 1);
    gfx_button((int16_t)(cx + 154), (int16_t)(cy + 3), 78, 17, "WiFi/NTP", th, s_tab == 2, s_tab == 2);
    gfx_hline((int16_t)(cx + 4), (int16_t)(cy + 21), (int16_t)(cw - 8), th->border_dark);

    if (s_tab == 0) {
        draw_general_tab(cx, cy, cw, th);
    } else if (s_tab == 1) {
        draw_bt_tab(cx, cy, cw, ch, th);
    } else {
        draw_wifi_tab(cx, cy, cw, ch, th);
    }
}

static void settings_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win;
    if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_TAB) {
            if (s_tab == 2 && s_wifi_field > 0) {
                /* Inside Wi-Fi text fields, Tab cycles SSID -> Pass -> List */
                s_wifi_field = (s_wifi_field + 1) % 3;
            } else {
                s_tab = (s_tab + 1) % 3;
                s_wifi_field = 0;
            }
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
            return;
        }
        if (s_tab == 2) {
            ensure_wifi_fields_loaded();
            if (s_wifi_field == 1 || s_wifi_field == 2) {
                char *buf = (s_wifi_field == 1) ? s_wifi_ssid : s_wifi_pass;
                size_t cap = (s_wifi_field == 1) ? sizeof(s_wifi_ssid) : sizeof(s_wifi_pass);
                size_t len = strlen(buf);
                if (evt->key == VOS_KEY_ESC) {
                    s_wifi_field = 0;
                } else if (evt->key == VOS_KEY_ENTER) {
                    if (s_wifi_field == 1) s_wifi_field = 2;
                    else wifi_join_and_save();
                } else if (evt->key == VOS_KEY_BACKSPACE) {
                    if (len > 0) buf[len - 1] = '\0';
                } else if (evt->key >= 32 && evt->key <= 126) {
                    if (len + 1 < cap) {
                        buf[len] = (char)evt->key;
                        buf[len + 1] = '\0';
                    }
                }
                return;
            }

            vos_wifi_ap_t aps[VOS_WIFI_MAX_APS];
            int count = vos_net_get_scan_results(aps, VOS_WIFI_MAX_APS);
            if (evt->key == 's' || evt->key == 'S') {
                vos_net_start_scan();
                hal_beep(980, 18);
            } else if (evt->key == 'n' || evt->key == 'N') {
                vos_net_sync_ntp_now();
                hal_beep(1046, 18);
            } else if (evt->key == VOS_KEY_UP && s_wifi_sel > 0) {
                s_wifi_sel--;
            } else if (evt->key == VOS_KEY_DOWN && s_wifi_sel + 1 < count) {
                s_wifi_sel++;
            } else if (evt->key == VOS_KEY_ENTER) {
                if (count > 0 && s_wifi_sel < count) {
                    snprintf(s_wifi_ssid, sizeof(s_wifi_ssid), "%s", aps[s_wifi_sel].ssid);
                    s_wifi_field = 2; /* Focus password entry */
                    hal_beep(980, 15);
                } else if (s_wifi_ssid[0]) {
                    wifi_join_and_save();
                }
            }
        }
        return;
    }

    if (evt->type != VOS_EVT_MOUSE_DOWN || evt->button != 1) return;

    /* Tab clicks */
    vos_rect_t r_t0 = { (int16_t)(cx + 4),   (int16_t)(cy + 3), 68, 17 };
    vos_rect_t r_t1 = { (int16_t)(cx + 75),  (int16_t)(cy + 3), 76, 17 };
    vos_rect_t r_t2 = { (int16_t)(cx + 154), (int16_t)(cy + 3), 78, 17 };
    if (vos_rect_contains(r_t0, evt->x, evt->y)) { s_tab = 0; s_wifi_field = 0; hal_beep(880, 12); return; }
    if (vos_rect_contains(r_t1, evt->x, evt->y)) { s_tab = 1; s_wifi_field = 0; hal_beep(880, 12); return; }
    if (vos_rect_contains(r_t2, evt->x, evt->y)) { s_tab = 2; s_wifi_field = 0; hal_beep(880, 12); return; }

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
            return;
        }
        vos_rect_t r_log = { x, (int16_t)(ty + 23), 212, 19 };
        if (vos_rect_contains(r_log, evt->x, evt->y)) {
            bool next = !vos_log_is_enabled();
            vos_log_set_enabled(next);
            persist_current_settings();
            vos_log("LOG", "USB debug log %s", next ? "ENABLED" : "DISABLED");
            hal_beep(next ? 1046 : 520, 18);
        }
    } else if (s_tab == 1) {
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
    } else {
        /* Wi-Fi / NTP tab mouse clicks */
        ensure_wifi_fields_loaded();
        int16_t x = (int16_t)(cx + 6);
        int16_t by = (int16_t)(cy + 47);

        vos_rect_t r_scan = { x,                  by, 44, 17 };
        vos_rect_t r_join = { (int16_t)(x + 47),  by, 44, 17 };
        vos_rect_t r_sync = { (int16_t)(x + 94),  by, 68, 17 };
        vos_rect_t r_disc = { (int16_t)(x + 165), by, 48, 17 };
        if (vos_rect_contains(r_scan, evt->x, evt->y)) { vos_net_start_scan(); hal_beep(980, 18); return; }
        if (vos_rect_contains(r_join, evt->x, evt->y)) { wifi_join_and_save(); return; }
        if (vos_rect_contains(r_sync, evt->x, evt->y)) { vos_net_sync_ntp_now(); hal_beep(1046, 18); return; }
        if (vos_rect_contains(r_disc, evt->x, evt->y)) { vos_net_disconnect(); hal_beep(520, 20); return; }

        int16_t fw = (int16_t)(cw - 56);
        vos_rect_t r_ssid = { (int16_t)(x + 42), (int16_t)(by + 20), fw, 15 };
        vos_rect_t r_pass = { (int16_t)(x + 42), (int16_t)(by + 37), fw, 15 };
        if (vos_rect_contains(r_ssid, evt->x, evt->y)) { s_wifi_field = 1; return; }
        if (vos_rect_contains(r_pass, evt->x, evt->y)) { s_wifi_field = 2; return; }

        int16_t tzy = (int16_t)(by + 55);
        vos_rect_t r_tzm = { (int16_t)(x + 86),  tzy, 24, 16 };
        vos_rect_t r_tzp = { (int16_t)(x + 113), tzy, 24, 16 };
        vos_rect_t r_24h = { (int16_t)(x + 144), tzy, 68, 16 };
        if (vos_rect_contains(r_tzm, evt->x, evt->y)) {
            vos_net_set_tz_offset((int8_t)(vos_net_get_tz_offset() - 1));
            persist_current_settings();
            hal_beep(740, 12);
            return;
        }
        if (vos_rect_contains(r_tzp, evt->x, evt->y)) {
            vos_net_set_tz_offset((int8_t)(vos_net_get_tz_offset() + 1));
            persist_current_settings();
            hal_beep(920, 12);
            return;
        }
        if (vos_rect_contains(r_24h, evt->x, evt->y)) {
            vos_net_set_clock_24h(!vos_net_get_clock_24h());
            persist_current_settings();
            hal_beep(880, 12);
            return;
        }

        int16_t ly = (int16_t)(tzy + 20);
        int16_t lw = (int16_t)(cw - 12);
        int16_t lh = (int16_t)(cy + ch - ly - 13);
        vos_rect_t r_list = { x, ly, lw, lh };
        if (vos_rect_contains(r_list, evt->x, evt->y)) {
            s_wifi_field = 0;
            vos_wifi_ap_t aps[VOS_WIFI_MAX_APS];
            int count = vos_net_get_scan_results(aps, VOS_WIFI_MAX_APS);
            int row = (evt->y - (ly + 2)) / 13;
            if (row >= 0 && row < count) {
                s_wifi_sel = row;
                snprintf(s_wifi_ssid, sizeof(s_wifi_ssid), "%s", aps[row].ssid);
                s_wifi_field = 2; /* Ready to type password */
                hal_beep(920, 14);
            }
        }
    }
}

void app_settings_open_bt_tab(void) {
    s_tab = 1;
    s_wifi_field = 0;
}

void app_settings_open_wifi_tab(void) {
    s_tab = 2;
    s_wifi_field = 0;
}

static const vos_app_desc_t s_settings_app = {
    .id          = "settings",
    .name        = "Settings",
    .short_label = "Config",
    .category    = VOS_CAT_SYSTEM,
    .default_w   = 244,
    .default_h   = 222,
    .on_open     = NULL,
    .on_close    = NULL,
    .on_draw     = settings_draw,
    .on_event    = settings_event
};

const vos_app_desc_t *app_settings_desc(void) {
    return &s_settings_app;
}
