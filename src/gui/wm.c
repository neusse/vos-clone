#include "gui/wm.h"
#include "gui/gfx.h"
#include "core/vos_bt_mouse.h"

#include <stdio.h>
#include <string.h>

static const vos_app_desc_t *s_apps[VOS_MAX_APPS];
static int s_app_count = 0;

/* Windows ordered back-to-front: index (s_win_count - 1) is focused/topmost */
static vos_window_t s_windows[VOS_MAX_WINDOWS];
static int s_win_order[VOS_MAX_WINDOWS];
static int s_win_count = 0;

static int s_theme_idx = 0;
static vos_theme_t s_theme;

static bool s_apps_menu_open = false;
static int  s_apps_menu_sel = 0;

static bool s_ctx_menu_open = false;
static int16_t s_ctx_x = 0, s_ctx_y = 0;

/* Window drag state */
static int s_drag_slot = -1;
static int16_t s_drag_off_x = 0;
static int16_t s_drag_off_y = 0;

static int find_free_slot(void) {
    for (int i = 0; i < VOS_MAX_WINDOWS; i++) {
        if (!s_windows[i].active) return i;
    }
    return -1;
}

static void bring_to_front_slot(int slot) {
    int pos = -1;
    for (int i = 0; i < s_win_count; i++) {
        if (s_win_order[i] == slot) {
            pos = i;
            break;
        }
    }
    if (pos < 0 || pos == s_win_count - 1) return;
    for (int i = pos; i < s_win_count - 1; i++) {
        s_win_order[i] = s_win_order[i + 1];
    }
    s_win_order[s_win_count - 1] = slot;
}

static void get_client_rect(const vos_window_t *w, int16_t *cx, int16_t *cy, int16_t *cw, int16_t *ch) {
    *cx = (int16_t)(w->x + 3);
    *cy = (int16_t)(w->y + VOS_TITLEBAR_H + 3);
    *cw = (int16_t)(w->w - 6);
    *ch = (int16_t)(w->h - VOS_TITLEBAR_H - 6);
}

void wm_init(void) {
    memset(s_windows, 0, sizeof(s_windows));
    s_win_count = 0;
    s_app_count = 0;
    s_apps_menu_open = false;
    s_ctx_menu_open = false;
    s_drag_slot = -1;
    wm_set_theme(0);
}

void wm_register_app(const vos_app_desc_t *app) {
    if (!app || s_app_count >= VOS_MAX_APPS) return;
    s_apps[s_app_count++] = app;
}

void wm_set_theme(int theme_index) {
    if (theme_index < 0) theme_index = 0;
    s_theme_idx = theme_index % VOS_THEME_COUNT;
    s_theme = vos_get_theme_preset(s_theme_idx);
}

int wm_get_theme_index(void) {
    return s_theme_idx;
}

const vos_theme_t *wm_get_theme(void) {
    return &s_theme;
}

vos_window_t *wm_open_app(const char *app_id) {
    if (!app_id) return NULL;

    /* If app is already open, focus it */
    for (int i = 0; i < s_win_count; i++) {
        int slot = s_win_order[i];
        if (s_windows[slot].active && strcmp(s_windows[slot].app->id, app_id) == 0) {
            bring_to_front_slot(slot);
            s_apps_menu_open = false;
            s_ctx_menu_open = false;
            return &s_windows[slot];
        }
    }

    const vos_app_desc_t *app = NULL;
    for (int i = 0; i < s_app_count; i++) {
        if (strcmp(s_apps[i]->id, app_id) == 0) {
            app = s_apps[i];
            break;
        }
    }
    if (!app) return NULL;

    int slot = find_free_slot();
    if (slot < 0) return NULL;

    vos_window_t *w = &s_windows[slot];
    memset(w, 0, sizeof(*w));
    w->active = true;
    w->app = app;
    snprintf(w->title, sizeof(w->title), "%s", app->name);
    w->w = app->default_w > 0 ? app->default_w : 220;
    w->h = app->default_h > 0 ? app->default_h : 180;
    if (w->w > VOS_SCREEN_W - 8) w->w = VOS_SCREEN_W - 8;
    if (w->h > VOS_SCREEN_H - VOS_TASKBAR_H - 8) w->h = VOS_SCREEN_H - VOS_TASKBAR_H - 8;

    /* Cascade window positions cleanly within 320x(320-22) */
    int16_t cascade = (int16_t)((s_win_count % 5) * 14);
    w->x = (int16_t)(18 + cascade);
    w->y = (int16_t)(12 + cascade);
    if (w->x + w->w > VOS_SCREEN_W - 4) w->x = (int16_t)(VOS_SCREEN_W - w->w - 4);
    if (w->y + w->h > VOS_SCREEN_H - VOS_TASKBAR_H - 4) {
        w->y = (int16_t)(VOS_SCREEN_H - VOS_TASKBAR_H - w->h - 4);
    }
    if (w->x < 2) w->x = 2;
    if (w->y < 2) w->y = 2;

    s_win_order[s_win_count++] = slot;
    s_apps_menu_open = false;
    s_ctx_menu_open = false;

    if (app->on_open) {
        app->on_open(w);
    }
    hal_beep(1175, 20);
    return w;
}

void wm_close_window(vos_window_t *win) {
    if (!win || !win->active) return;
    int slot = (int)(win - s_windows);
    if (slot < 0 || slot >= VOS_MAX_WINDOWS) return;

    if (win->app && win->app->on_close) {
        win->app->on_close(win);
    }
    win->active = false;
    if (s_drag_slot == slot) s_drag_slot = -1;

    for (int i = 0; i < s_win_count; i++) {
        if (s_win_order[i] == slot) {
            for (int j = i; j < s_win_count - 1; j++) {
                s_win_order[j] = s_win_order[j + 1];
            }
            s_win_count--;
            break;
        }
    }
    hal_beep(523, 20);
}

static vos_rect_t apps_menu_rect(void) {
    int16_t item_h = 18;
    int16_t h = (int16_t)(16 + s_app_count * item_h + 6);
    int16_t w = 136;
    vos_rect_t r = { 2, (int16_t)(VOS_SCREEN_H - VOS_TASKBAR_H - h - 2), w, h };
    return r;
}

static vos_rect_t desktop_icon_rect(int idx) {
    int col = idx / 5;
    int row = idx % 5;
    vos_rect_t r = {
        (int16_t)(8 + col * 62),
        (int16_t)(10 + row * 54),
        54,
        46
    };
    return r;
}

static const char *cat_tag(vos_app_category_t cat) {
    switch (cat) {
        case VOS_CAT_GAMES:     return "G";
        case VOS_CAT_MEDIA:     return "M";
        case VOS_CAT_SYSTEM:    return "S";
        case VOS_CAT_UTILITIES:
        default:                return "U";
    }
}

bool wm_handle_event(const vos_event_t *evt) {
    if (!evt) return true;
    if (evt->type == VOS_EVT_QUIT) return false;

    /* Global keyboard shortcuts */
    if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_F2) {
            s_apps_menu_open = !s_apps_menu_open;
            s_ctx_menu_open = false;
            hal_beep(880, 15);
            return true;
        }
        if (evt->key == VOS_KEY_ESC) {
            if (s_apps_menu_open || s_ctx_menu_open) {
                s_apps_menu_open = false;
                s_ctx_menu_open = false;
                return true;
            }
            if ((evt->mods & 0x04u) && s_win_count > 0) {
                wm_close_window(&s_windows[s_win_order[s_win_count - 1]]);
                return true;
            }
        }
        if (s_apps_menu_open) {
            if (evt->key == VOS_KEY_UP && s_app_count > 0) {
                s_apps_menu_sel = (s_apps_menu_sel - 1 + s_app_count) % s_app_count;
                return true;
            }
            if (evt->key == VOS_KEY_DOWN && s_app_count > 0) {
                s_apps_menu_sel = (s_apps_menu_sel + 1) % s_app_count;
                return true;
            }
            if (evt->key == VOS_KEY_ENTER && s_app_count > 0) {
                wm_open_app(s_apps[s_apps_menu_sel]->id);
                return true;
            }
        }
        if (evt->key == VOS_KEY_TAB && s_win_count > 1 && (evt->mods & 0x04u)) {
            /* Alt+Tab cycles windows */
            int bottom = s_win_order[0];
            bring_to_front_slot(bottom);
            return true;
        }
        /* Forward key event to focused window */
        if (s_win_count > 0) {
            vos_window_t *top = &s_windows[s_win_order[s_win_count - 1]];
            if (top->app && top->app->on_event) {
                int16_t cx, cy, cw, ch;
                get_client_rect(top, &cx, &cy, &cw, &ch);
                top->app->on_event(top, evt, cx, cy, cw, ch);
            }
        }
        return true;
    }

    if (evt->type == VOS_EVT_MOUSE_MOVE) {
        if (s_drag_slot >= 0 && s_windows[s_drag_slot].active) {
            vos_window_t *w = &s_windows[s_drag_slot];
            int16_t nx = (int16_t)(evt->x - s_drag_off_x);
            int16_t ny = (int16_t)(evt->y - s_drag_off_y);
            if (nx < -(w->w - 40)) nx = (int16_t)(-(w->w - 40));
            if (nx > VOS_SCREEN_W - 40) nx = VOS_SCREEN_W - 40;
            if (ny < 0) ny = 0;
            if (ny > VOS_SCREEN_H - VOS_TASKBAR_H - VOS_TITLEBAR_H) {
                ny = VOS_SCREEN_H - VOS_TASKBAR_H - VOS_TITLEBAR_H;
            }
            w->x = nx;
            w->y = ny;
            return true;
        }
        if (s_apps_menu_open) {
            vos_rect_t mr = apps_menu_rect();
            if (vos_rect_contains(mr, evt->x, evt->y)) {
                int idx = (evt->y - (mr.y + 16)) / 18;
                if (idx >= 0 && idx < s_app_count) s_apps_menu_sel = idx;
            }
            return true;
        }
        if (s_win_count > 0) {
            vos_window_t *top = &s_windows[s_win_order[s_win_count - 1]];
            if (top->app && top->app->on_event) {
                int16_t cx, cy, cw, ch;
                get_client_rect(top, &cx, &cy, &cw, &ch);
                top->app->on_event(top, evt, cx, cy, cw, ch);
            }
        }
        return true;
    }

    if (evt->type == VOS_EVT_MOUSE_UP) {
        if (s_drag_slot >= 0) {
            s_drag_slot = -1;
            return true;
        }
        if (s_win_count > 0) {
            vos_window_t *top = &s_windows[s_win_order[s_win_count - 1]];
            if (top->app && top->app->on_event) {
                int16_t cx, cy, cw, ch;
                get_client_rect(top, &cx, &cy, &cw, &ch);
                top->app->on_event(top, evt, cx, cy, cw, ch);
            }
        }
        return true;
    }

    if (evt->type == VOS_EVT_MOUSE_DOWN) {
        int16_t px = evt->x;
        int16_t py = evt->y;

        /* 1. Taskbar clicks */
        if (py >= VOS_SCREEN_H - VOS_TASKBAR_H) {
            s_ctx_menu_open = false;
            /* [V OS] start button */
            if (px >= 2 && px < 54) {
                s_apps_menu_open = !s_apps_menu_open;
                hal_beep(920, 15);
                return true;
            }
            /* BT badge click opens Settings -> BT Mouse */
            if (px >= VOS_SCREEN_W - 124 && px < VOS_SCREEN_W - 104) {
                extern void app_settings_open_bt_tab(void);
                app_settings_open_bt_tab();
                wm_open_app("settings");
                return true;
            }
            /* Cursor/Key mode badge click toggles virtual cursor mode */
            if (px >= VOS_SCREEN_W - 102 && px < VOS_SCREEN_W - 72) {
                bool cm = false;
                hal_get_pointer(NULL, NULL, &cm);
                hal_set_cursor_mode(!cm);
                hal_beep(cm ? 660 : 1046, 20);
                return true;
            }
            /* Taskbar window buttons */
            int16_t tx = 58;
            for (int i = 0; i < s_win_count; i++) {
                int slot = s_win_order[i];
                int16_t bw = 56;
                if (tx + bw > VOS_SCREEN_W - 128) break;
                if (px >= tx && px < tx + bw) {
                    bring_to_front_slot(slot);
                    s_apps_menu_open = false;
                    return true;
                }
                tx = (int16_t)(tx + bw + 2);
            }
            s_apps_menu_open = false;
            return true;
        }

        /* 2. Apps popup menu click */
        if (s_apps_menu_open) {
            vos_rect_t mr = apps_menu_rect();
            if (vos_rect_contains(mr, px, py)) {
                int idx = (py - (mr.y + 16)) / 18;
                if (idx >= 0 && idx < s_app_count) {
                    wm_open_app(s_apps[idx]->id);
                }
                return true;
            }
            s_apps_menu_open = false;
        }

        /* 3. Desktop right-click context menu */
        if (s_ctx_menu_open) {
            vos_rect_t cr = { s_ctx_x, s_ctx_y, 118, 58 };
            if (vos_rect_contains(cr, px, py)) {
                int item = (py - (cr.y + 3)) / 18;
                s_ctx_menu_open = false;
                if (item == 0) {
                    wm_set_theme(s_theme_idx + 1);
                    hal_beep(980, 18);
                } else if (item == 1) {
                    wm_open_app("notepad");
                } else if (item == 2) {
                    wm_open_app("sysinfo");
                }
                return true;
            }
            s_ctx_menu_open = false;
        }

        /* 4. Check windows front-to-back */
        for (int i = s_win_count - 1; i >= 0; i--) {
            int slot = s_win_order[i];
            vos_window_t *w = &s_windows[slot];
            vos_rect_t wr = { w->x, w->y, w->w, w->h };
            if (!vos_rect_contains(wr, px, py)) continue;

            bring_to_front_slot(slot);

            /* Close button [X] in top-right of title bar */
            vos_rect_t close_r = { (int16_t)(w->x + w->w - 16), (int16_t)(w->y + 3), 13, 12 };
            if (evt->button == 1 && vos_rect_contains(close_r, px, py)) {
                wm_close_window(w);
                return true;
            }

            /* Title bar drag */
            vos_rect_t title_r = { (int16_t)(w->x + 2), (int16_t)(w->y + 2), (int16_t)(w->w - 4), VOS_TITLEBAR_H };
            if (evt->button == 1 && vos_rect_contains(title_r, px, py)) {
                s_drag_slot = slot;
                s_drag_off_x = (int16_t)(px - w->x);
                s_drag_off_y = (int16_t)(py - w->y);
                return true;
            }

            /* Client area event */
            if (w->app && w->app->on_event) {
                int16_t cx, cy, cw, ch;
                get_client_rect(w, &cx, &cy, &cw, &ch);
                w->app->on_event(w, evt, cx, cy, cw, ch);
            }
            return true;
        }

        /* 5. Desktop background clicks */
        if (evt->button == 2) {
            s_ctx_menu_open = true;
            s_ctx_x = px;
            s_ctx_y = py;
            if (s_ctx_x + 120 > VOS_SCREEN_W) s_ctx_x = VOS_SCREEN_W - 120;
            if (s_ctx_y + 60 > VOS_SCREEN_H - VOS_TASKBAR_H) {
                s_ctx_y = VOS_SCREEN_H - VOS_TASKBAR_H - 60;
            }
            return true;
        }

        /* Desktop shortcut icons (single-click open for crisp handheld usability) */
        for (int i = 0; i < s_app_count; i++) {
            vos_rect_t ir = desktop_icon_rect(i);
            if (vos_rect_contains(ir, px, py)) {
                wm_open_app(s_apps[i]->id);
                return true;
            }
        }
    }

    return true;
}

static void draw_desktop(void) {
    gfx_reset_clip();
    gfx_fill_rect(0, 0, VOS_SCREEN_W, VOS_SCREEN_H - VOS_TASKBAR_H, s_theme.desktop_bg);

    /* Subtle retro dot grid */
    for (int16_t y = 8; y < VOS_SCREEN_H - VOS_TASKBAR_H; y = (int16_t)(y + 16)) {
        for (int16_t x = 8; x < VOS_SCREEN_W; x = (int16_t)(x + 16)) {
            gfx_pixel(x, y, s_theme.desktop_grid);
        }
    }

    /* Subtle bottom-right watermark */
    gfx_text(VOS_SCREEN_W - 118, VOS_SCREEN_H - VOS_TASKBAR_H - 22, "V OS / PicoCalc", s_theme.desktop_grid);
    gfx_text(VOS_SCREEN_W - 118, VOS_SCREEN_H - VOS_TASKBAR_H - 12, "F1:Cur  F2:Apps", s_theme.desktop_grid);

    /* Desktop icons */
    for (int i = 0; i < s_app_count; i++) {
        vos_rect_t ir = desktop_icon_rect(i);
        int16_t bx = (int16_t)(ir.x + 13);
        int16_t by = (int16_t)(ir.y + 3);
        gfx_panel_raised(bx, by, 28, 26, &s_theme, s_theme.panel_bg);
        gfx_fill_rect((int16_t)(bx + 3), (int16_t)(by + 3), 22, 6, s_theme.title_active);
        gfx_text_centered(bx, (int16_t)(by + 9), 28, 16, cat_tag(s_apps[i]->category), s_theme.text);

        const char *lbl = s_apps[i]->short_label ? s_apps[i]->short_label : s_apps[i]->name;
        gfx_text_centered(ir.x, (int16_t)(ir.y + 33), ir.w, 10, lbl, vos_rgb(245, 248, 250));
    }
}

static void draw_windows(void) {
    for (int i = 0; i < s_win_count; i++) {
        int slot = s_win_order[i];
        vos_window_t *w = &s_windows[slot];
        if (!w->active) continue;
        bool focused = (i == s_win_count - 1);

        gfx_reset_clip();
        /* Soft drop shadow */
        gfx_fill_rect((int16_t)(w->x + 3), (int16_t)(w->y + 3), w->w, w->h, vos_rgb(16, 20, 24));

        /* Outer raised frame */
        gfx_panel_raised(w->x, w->y, w->w, w->h, &s_theme, s_theme.window_bg);

        /* Title bar */
        vos_color_t tb = focused ? s_theme.title_active : s_theme.title_inactive;
        gfx_fill_rect((int16_t)(w->x + 2), (int16_t)(w->y + 2), (int16_t)(w->w - 4), VOS_TITLEBAR_H, tb);
        gfx_set_clip((int16_t)(w->x + 4), (int16_t)(w->y + 2), (int16_t)(w->w - 22), VOS_TITLEBAR_H);
        gfx_text((int16_t)(w->x + 6), (int16_t)(w->y + 6), w->title, s_theme.title_text);

        /* Close [X] button */
        gfx_reset_clip();
        gfx_button((int16_t)(w->x + w->w - 16), (int16_t)(w->y + 3), 13, 12, "X", &s_theme, false, false);

        /* Client area */
        int16_t cx, cy, cw, ch;
        get_client_rect(w, &cx, &cy, &cw, &ch);
        gfx_set_clip(cx, cy, cw, ch);
        gfx_fill_rect(cx, cy, cw, ch, s_theme.window_bg);
        if (w->app && w->app->on_draw) {
            w->app->on_draw(w, cx, cy, cw, ch, &s_theme);
        }
    }
    gfx_reset_clip();
}

static void draw_taskbar(void) {
    int16_t ty = VOS_SCREEN_H - VOS_TASKBAR_H;
    gfx_reset_clip();
    gfx_panel_raised(0, ty, VOS_SCREEN_W, VOS_TASKBAR_H, &s_theme, s_theme.panel_bg);

    /* [V OS] Start / Apps button */
    gfx_button(2, (int16_t)(ty + 2), 50, VOS_TASKBAR_H - 4, "V OS", &s_theme, s_apps_menu_open, s_apps_menu_open);

    /* Open window tabs */
    int16_t tx = 56;
    for (int i = 0; i < s_win_count; i++) {
        int slot = s_win_order[i];
        vos_window_t *w = &s_windows[slot];
        bool focused = (i == s_win_count - 1);
        int16_t bw = 54;
        if (tx + bw > VOS_SCREEN_W - 128) break;
        char short_t[7];
        snprintf(short_t, sizeof(short_t), "%.6s", w->title);
        gfx_button(tx, (int16_t)(ty + 2), bw, VOS_TASKBAR_H - 4, short_t, &s_theme, focused, false);
        tx = (int16_t)(tx + bw + 2);
    }

    /* Status tray: [BT] [CUR/KEY] [BAT%] [MM:SS] */
    vos_bt_state_t bts = vos_bt_mouse_state();
    bool bt_on = (bts == VOS_BT_CONNECTED);
    gfx_panel_sunken(VOS_SCREEN_W - 124, (int16_t)(ty + 3), 20, VOS_TASKBAR_H - 6, &s_theme,
                     bt_on ? s_theme.accent : s_theme.panel_bg);
    gfx_text_centered(VOS_SCREEN_W - 124, (int16_t)(ty + 3), 20, VOS_TASKBAR_H - 6,
                      "BT", bt_on ? s_theme.title_text : s_theme.text_dim);
    bool cursor_mode = false;
    hal_get_pointer(NULL, NULL, &cursor_mode);
    gfx_panel_sunken(VOS_SCREEN_W - 102, (int16_t)(ty + 3), 28, VOS_TASKBAR_H - 6, &s_theme,
                     cursor_mode ? s_theme.accent : s_theme.panel_bg);
    gfx_text_centered(VOS_SCREEN_W - 102, (int16_t)(ty + 3), 28, VOS_TASKBAR_H - 6,
                      cursor_mode ? "CUR" : "KEY",
                      cursor_mode ? s_theme.title_text : s_theme.text);

    vos_hw_info_t hw;
    hal_get_hw_info(&hw);
    char bat_buf[16];
    if (hw.battery_percent >= 0) {
        int pct = hw.battery_percent > 100 ? 100 : hw.battery_percent;
        snprintf(bat_buf, sizeof(bat_buf), "%d%%%s", pct, hw.battery_charging ? "+" : "");
    } else {
        snprintf(bat_buf, sizeof(bat_buf), "USB");
    }
    gfx_panel_sunken(VOS_SCREEN_W - 72, (int16_t)(ty + 3), 34, VOS_TASKBAR_H - 6, &s_theme, s_theme.panel_bg);
    gfx_text_centered(VOS_SCREEN_W - 72, (int16_t)(ty + 3), 34, VOS_TASKBAR_H - 6, bat_buf, s_theme.text);

    uint32_t secs = hal_millis() / 1000u;
    char clk_buf[8];
    snprintf(clk_buf, sizeof(clk_buf), "%02u:%02u", (unsigned)((secs / 60u) % 60u), (unsigned)(secs % 60u));
    gfx_panel_sunken(VOS_SCREEN_W - 36, (int16_t)(ty + 3), 34, VOS_TASKBAR_H - 6, &s_theme, s_theme.panel_bg);
    gfx_text_centered(VOS_SCREEN_W - 36, (int16_t)(ty + 3), 34, VOS_TASKBAR_H - 6, clk_buf, s_theme.text);
}

static void draw_menus(void) {
    gfx_reset_clip();

    if (s_apps_menu_open) {
        vos_rect_t mr = apps_menu_rect();
        gfx_panel_raised(mr.x, mr.y, mr.w, mr.h, &s_theme, s_theme.panel_bg);
        gfx_fill_rect((int16_t)(mr.x + 2), (int16_t)(mr.y + 2), (int16_t)(mr.w - 4), 13, s_theme.title_active);
        gfx_text((int16_t)(mr.x + 6), (int16_t)(mr.y + 5), "V OS Apps", s_theme.title_text);

        for (int i = 0; i < s_app_count; i++) {
            int16_t iy = (int16_t)(mr.y + 16 + i * 18);
            bool sel = (i == s_apps_menu_sel);
            if (sel) {
                gfx_fill_rect((int16_t)(mr.x + 3), iy, (int16_t)(mr.w - 6), 17, s_theme.accent);
            }
            char line[24];
            snprintf(line, sizeof(line), "[%s] %.12s", cat_tag(s_apps[i]->category), s_apps[i]->name);
            gfx_text((int16_t)(mr.x + 7), (int16_t)(iy + 5), line, sel ? s_theme.title_text : s_theme.text);
        }
    }

    if (s_ctx_menu_open) {
        static const char *ITEMS[3] = { "Next Theme", "New Text Pad", "System Info" };
        gfx_panel_raised(s_ctx_x, s_ctx_y, 118, 58, &s_theme, s_theme.panel_bg);
        for (int i = 0; i < 3; i++) {
            gfx_text((int16_t)(s_ctx_x + 8), (int16_t)(s_ctx_y + 7 + i * 18), ITEMS[i], s_theme.text);
        }
    }
}

void wm_render(void) {
    draw_desktop();
    draw_windows();
    draw_taskbar();
    draw_menus();

    int16_t px = 0, py = 0;
    bool cm = false;
    hal_get_pointer(&px, &py, &cm);
    gfx_reset_clip();
    gfx_draw_cursor(px, py, cm);
}
