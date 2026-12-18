#include "gui/wm.h"
#include "gui/gfx.h"
#include "gui/modal.h"
#include "core/vos_bt_mouse.h"
#include "core/vos_log.h"
#include "core/vos_net.h"
#include "core/vos_screenshot.h"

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

/* Categorized [V OS] start menu + submenu state */
static bool s_apps_menu_open = false;
static int  s_cat_sel = 0;         /* 0..VOS_CAT_COUNT-1 */
static bool s_submenu_open = false;
static int  s_sub_sel = 0;

static bool s_ctx_menu_open = false;
static int16_t s_ctx_x = 0, s_ctx_y = 0;

/* Window drag state */
static int s_drag_slot = -1;
static int16_t s_drag_off_x = 0;
static int16_t s_drag_off_y = 0;

/* Dirty-frame skip tracking */
static bool s_dirty = true;
static uint32_t s_last_half_sec = 0xFFFFFFFFu;
static int16_t s_last_px = -1, s_last_py = -1;
static bool s_last_cm = false;
static vos_bt_state_t s_last_bt = VOS_BT_OFF;
static vos_wifi_state_t s_last_wifi = VOS_WIFI_OFF;
static vos_ntp_state_t s_last_ntp = VOS_NTP_IDLE;

/* Optional background countdown badge in Taskbar */
static char s_timer_badge[12];
static bool s_timer_alerting = false;

/* Transient top-center toast notification (e.g. F10 screenshot saved) */
static char     s_toast_text[40];
static bool     s_toast_err = false;
static uint32_t s_toast_until_ms = 0;
static bool     s_toast_visible = false;
static uint32_t s_last_shot_ms = 0;

static const char *CAT_NAMES[VOS_CAT_COUNT] = {
    "Utilities",
    "Games",
    "Media",
    "System"
};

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
    s_dirty = true;
}

static void get_client_rect(const vos_window_t *w, int16_t *cx, int16_t *cy, int16_t *cw, int16_t *ch) {
    *cx = (int16_t)(w->x + 3);
    *cy = (int16_t)(w->y + VOS_TITLEBAR_H + 3);
    *cw = (int16_t)(w->w - 6);
    *ch = (int16_t)(w->h - VOS_TITLEBAR_H - 6);
}

static int collect_cat_apps(vos_app_category_t cat, const vos_app_desc_t **out, int max_out) {
    int n = 0;
    for (int i = 0; i < s_app_count && n < max_out; i++) {
        if (s_apps[i]->category == cat) {
            out[n++] = s_apps[i];
        }
    }
    return n;
}

void wm_mark_dirty(void) {
    s_dirty = true;
}

void wm_set_timer_badge(const char *text, bool alerting) {
    char next[12];
    if (text && text[0]) {
        snprintf(next, sizeof(next), "%.11s", text);
    } else {
        next[0] = '\0';
    }
    if (strcmp(next, s_timer_badge) != 0 || alerting != s_timer_alerting) {
        snprintf(s_timer_badge, sizeof(s_timer_badge), "%s", next);
        s_timer_alerting = alerting;
        s_dirty = true;
    }
}

void wm_show_toast(const char *text, bool is_error) {
    if (!text || !text[0]) {
        s_toast_visible = false;
        s_dirty = true;
        return;
    }
    snprintf(s_toast_text, sizeof(s_toast_text), "%.39s", text);
    s_toast_err = is_error;
    s_toast_until_ms = hal_millis() + 2200u;
    s_toast_visible = true;
    s_dirty = true;
}

bool wm_take_screenshot(char *out_path, size_t out_path_size) {
    char saved[VOS_FS_MAX_PATH];
    saved[0] = '\0';
    vos_fs_err_t err = vos_screenshot_save(hal_framebuffer(), VOS_SCREEN_W, VOS_SCREEN_H,
                                           saved, sizeof(saved));
    if (err == VOS_FS_OK) {
        if (out_path && out_path_size > 0) {
            snprintf(out_path, out_path_size, "%s", saved);
        }
        const char *base = strrchr(saved, '/');
        base = base ? base + 1 : saved;
        char msg[40];
        snprintf(msg, sizeof(msg), "Saved %.28s", base);
        wm_show_toast(msg, false);
        vos_log("SHOT", "Saved %s", saved);
        hal_beep(1480, 25);
        return true;
    }
    vos_log("SHOT", "Failed err=%d", (int)err);
    if (err == VOS_FS_ERR_NO_MEDIA) {
        wm_show_toast("Screenshot: No SD Card!", true);
    } else {
        wm_show_toast("Screenshot failed!", true);
    }
    hal_beep(260, 50);
    return false;
}

bool wm_needs_redraw(void) {
    if (s_dirty) return true;

    /* Expire transient toast banner cleanly */
    if (s_toast_visible && (int32_t)(hal_millis() - s_toast_until_ms) >= 0) {
        s_toast_visible = false;
        return true;
    }

    /* Check pointer / cursor mode changes */
    int16_t px = 0, py = 0;
    bool cm = false;
    hal_get_pointer(&px, &py, &cm);
    if (px != s_last_px || py != s_last_py || cm != s_last_cm) return true;

    /* Check BT / Wi-Fi / NTP state changes */
    if (vos_bt_mouse_state() != s_last_bt) return true;
    if (vos_net_wifi_state() != s_last_wifi) return true;
    if (vos_net_ntp_state() != s_last_ntp) return true;

    /* 500 ms heartbeat for taskbar clock, blinking text carets, BT scan blink & timer alert */
    uint32_t half_sec = hal_millis() / 500u;
    if (half_sec != s_last_half_sec) return true;

    /* Continuous-redraw apps (games, VScript runner, active timer) */
    for (int i = 0; i < s_win_count; i++) {
        vos_window_t *w = &s_windows[s_win_order[i]];
        if (w->active && w->app && w->app->continuous_redraw) {
            return true;
        }
    }
    return false;
}

void wm_init(void) {
    memset(s_windows, 0, sizeof(s_windows));
    s_win_count = 0;
    s_app_count = 0;
    s_apps_menu_open = false;
    s_submenu_open = false;
    s_cat_sel = 0;
    s_sub_sel = 0;
    s_ctx_menu_open = false;
    s_drag_slot = -1;
    s_timer_badge[0] = '\0';
    s_timer_alerting = false;
    s_toast_visible = false;
    s_dirty = true;
    modal_init();
    wm_set_theme(0);
}

void wm_register_app(const vos_app_desc_t *app) {
    if (!app || s_app_count >= VOS_MAX_APPS) return;
    s_apps[s_app_count++] = app;
    s_dirty = true;
}

void wm_set_theme(int theme_index) {
    if (theme_index < 0) theme_index = 0;
    s_theme_idx = theme_index % VOS_THEME_COUNT;
    s_theme = vos_get_theme_preset(s_theme_idx);
    s_dirty = true;
}

int wm_get_theme_index(void) {
    return s_theme_idx;
}

const vos_theme_t *wm_get_theme(void) {
    return &s_theme;
}

void wm_toggle_maximize(vos_window_t *win) {
    if (!win || !win->active) return;
    if (!win->maximized) {
        win->restore_x = win->x;
        win->restore_y = win->y;
        win->restore_w = win->w;
        win->restore_h = win->h;
        win->x = 0;
        win->y = 0;
        win->w = VOS_SCREEN_W;
        win->h = (int16_t)(VOS_SCREEN_H - VOS_TASKBAR_H);
        win->maximized = true;
    } else {
        win->x = win->restore_x;
        win->y = win->restore_y;
        win->w = win->restore_w;
        win->h = win->restore_h;
        win->maximized = false;
    }
    s_dirty = true;
    hal_beep(win->maximized ? 1046 : 784, 15);
}

vos_window_t *wm_open_app(const char *app_id) {
    if (!app_id) return NULL;

    /* If app is already open, focus it */
    for (int i = 0; i < s_win_count; i++) {
        int slot = s_win_order[i];
        if (s_windows[slot].active && strcmp(s_windows[slot].app->id, app_id) == 0) {
            bring_to_front_slot(slot);
            s_apps_menu_open = false;
            s_submenu_open = false;
            s_ctx_menu_open = false;
            s_dirty = true;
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
    w->restore_x = w->x;
    w->restore_y = w->y;
    w->restore_w = w->w;
    w->restore_h = w->h;

    s_win_order[s_win_count++] = slot;
    s_apps_menu_open = false;
    s_submenu_open = false;
    s_ctx_menu_open = false;
    s_dirty = true;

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
    s_dirty = true;
    hal_beep(523, 20);
}

static vos_rect_t cat_menu_rect(void) {
    int16_t item_h = 20;
    int16_t h = (int16_t)(16 + VOS_CAT_COUNT * item_h + 6);
    int16_t w = 114;
    vos_rect_t r = { 2, (int16_t)(VOS_SCREEN_H - VOS_TASKBAR_H - h - 2), w, h };
    return r;
}

static vos_rect_t sub_menu_rect(int cat_idx, int app_count) {
    vos_rect_t mr = cat_menu_rect();
    int16_t item_h = 18;
    int count = app_count > 0 ? app_count : 1;
    int16_t h = (int16_t)(6 + count * item_h);
    int16_t w = 132;
    int16_t y = (int16_t)(mr.y + 16 + cat_idx * 20);
    if (y + h > VOS_SCREEN_H - VOS_TASKBAR_H - 2) {
        y = (int16_t)(VOS_SCREEN_H - VOS_TASKBAR_H - h - 2);
    }
    if (y < 4) y = 4;
    vos_rect_t r = { (int16_t)(mr.x + mr.w - 2), y, w, h };
    return r;
}

static vos_rect_t desktop_icon_rect(int idx) {
    int col = idx / 5;
    int row = idx % 5;
    vos_rect_t r = {
        (int16_t)(8 + col * 60),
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

static void clamp_window_pos(vos_window_t *w) {
    if (w->x < -(w->w - 40)) w->x = (int16_t)(-(w->w - 40));
    if (w->x > VOS_SCREEN_W - 40) w->x = VOS_SCREEN_W - 40;
    if (w->y < 0) w->y = 0;
    if (w->y > VOS_SCREEN_H - VOS_TASKBAR_H - VOS_TITLEBAR_H) {
        w->y = VOS_SCREEN_H - VOS_TASKBAR_H - VOS_TITLEBAR_H;
    }
}

bool wm_handle_event(const vos_event_t *evt) {
    if (!evt) return true;
    if (evt->type == VOS_EVT_QUIT) return false;
    s_dirty = true;

    /* Global screenshot capture (F10 = 0x90 / 0x8A, Shift+F5, or F5) with 800ms debounce */
    if (evt->type == VOS_EVT_KEY_DOWN &&
        (evt->key == VOS_KEY_F10 || evt->key == 0x8Au || evt->key == VOS_KEY_F5)) {
        uint32_t now = hal_millis();
        if (now - s_last_shot_ms >= 800u) {
            s_last_shot_ms = now;
            (void)wm_take_screenshot(NULL, 0);
        }
        return true;
    }

    /* Active modal intercepts all input until closed */
    if (modal_is_open()) {
        return modal_handle_event(evt);
    }

    /* Forward key-up to focused window (for smooth game controls) */
    if (evt->type == VOS_EVT_KEY_UP) {
        if (s_win_count > 0 && !s_apps_menu_open) {
            vos_window_t *top = &s_windows[s_win_order[s_win_count - 1]];
            if (top->app && top->app->on_event) {
                int16_t cx, cy, cw, ch;
                get_client_rect(top, &cx, &cy, &cw, &ch);
                top->app->on_event(top, evt, cx, cy, cw, ch);
            }
        }
        return true;
    }

    /* Mouse wheel forwarding (focused window or window under pointer) */
    if (evt->type == VOS_EVT_MOUSE_WHEEL) {
        if (s_win_count > 0) {
            vos_window_t *target = &s_windows[s_win_order[s_win_count - 1]];
            for (int i = s_win_count - 1; i >= 0; i--) {
                vos_window_t *w = &s_windows[s_win_order[i]];
                vos_rect_t wr = { w->x, w->y, w->w, w->h };
                if (vos_rect_contains(wr, evt->x, evt->y)) {
                    target = w;
                    break;
                }
            }
            if (target->app && target->app->on_event) {
                int16_t cx, cy, cw, ch;
                get_client_rect(target, &cx, &cy, &cw, &ch);
                target->app->on_event(target, evt, cx, cy, cw, ch);
            }
        }
        return true;
    }

    /* Global keyboard shortcuts */
    if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_F2) {
            s_apps_menu_open = !s_apps_menu_open;
            s_submenu_open = s_apps_menu_open;
            s_sub_sel = 0;
            s_ctx_menu_open = false;
            hal_beep(880, 15);
            return true;
        }
        if (evt->key == VOS_KEY_ESC) {
            if (s_apps_menu_open || s_ctx_menu_open) {
                s_apps_menu_open = false;
                s_submenu_open = false;
                s_ctx_menu_open = false;
                return true;
            }
            if ((evt->mods & 0x04u) && s_win_count > 0) {
                wm_close_window(&s_windows[s_win_order[s_win_count - 1]]);
                return true;
            }
        }

        /* Categorized [V OS] menu keyboard navigation */
        if (s_apps_menu_open) {
            const vos_app_desc_t *cat_apps[VOS_MAX_APPS];
            int cat_n = collect_cat_apps((vos_app_category_t)s_cat_sel, cat_apps, VOS_MAX_APPS);

            if (!s_submenu_open) {
                if (evt->key == VOS_KEY_UP) {
                    s_cat_sel = (s_cat_sel - 1 + VOS_CAT_COUNT) % VOS_CAT_COUNT;
                    s_sub_sel = 0;
                    return true;
                }
                if (evt->key == VOS_KEY_DOWN) {
                    s_cat_sel = (s_cat_sel + 1) % VOS_CAT_COUNT;
                    s_sub_sel = 0;
                    return true;
                }
                if (evt->key == VOS_KEY_RIGHT || evt->key == VOS_KEY_ENTER) {
                    s_submenu_open = true;
                    s_sub_sel = 0;
                    return true;
                }
            } else {
                if (evt->key == VOS_KEY_LEFT || evt->key == VOS_KEY_BACKSPACE) {
                    s_submenu_open = false;
                    return true;
                }
                if (evt->key == VOS_KEY_UP && cat_n > 0) {
                    s_sub_sel = (s_sub_sel - 1 + cat_n) % cat_n;
                    return true;
                }
                if (evt->key == VOS_KEY_DOWN && cat_n > 0) {
                    s_sub_sel = (s_sub_sel + 1) % cat_n;
                    return true;
                }
                if (evt->key == VOS_KEY_ENTER && cat_n > 0) {
                    if (s_sub_sel >= cat_n) s_sub_sel = 0;
                    wm_open_app(cat_apps[s_sub_sel]->id);
                    return true;
                }
            }
            return true;
        }

        /* Alt+Tab cycles windows */
        if (evt->key == VOS_KEY_TAB && s_win_count > 1 && (evt->mods & 0x04u)) {
            int bottom = s_win_order[0];
            bring_to_front_slot(bottom);
            return true;
        }

        /* Alt+Enter toggles maximize/restore on focused window */
        if (evt->key == VOS_KEY_ENTER && (evt->mods & 0x04u) && s_win_count > 0) {
            wm_toggle_maximize(&s_windows[s_win_order[s_win_count - 1]]);
            return true;
        }

        /* Alt+Arrows moves focused window (Shift+Alt+Arrows = 24px step) */
        if ((evt->mods & 0x04u) && s_win_count > 0 &&
            (evt->key == VOS_KEY_LEFT || evt->key == VOS_KEY_RIGHT ||
             evt->key == VOS_KEY_UP   || evt->key == VOS_KEY_DOWN)) {
            vos_window_t *top = &s_windows[s_win_order[s_win_count - 1]];
            if (top->maximized) {
                wm_toggle_maximize(top);
            }
            int16_t step = (evt->mods & 0x01u) ? 24 : 8;
            if (evt->key == VOS_KEY_LEFT)  top->x = (int16_t)(top->x - step);
            if (evt->key == VOS_KEY_RIGHT) top->x = (int16_t)(top->x + step);
            if (evt->key == VOS_KEY_UP)    top->y = (int16_t)(top->y - step);
            if (evt->key == VOS_KEY_DOWN)  top->y = (int16_t)(top->y + step);
            clamp_window_pos(top);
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
            w->x = (int16_t)(evt->x - s_drag_off_x);
            w->y = (int16_t)(evt->y - s_drag_off_y);
            clamp_window_pos(w);
            return true;
        }
        if (s_apps_menu_open) {
            vos_rect_t mr = cat_menu_rect();
            if (vos_rect_contains(mr, evt->x, evt->y)) {
                int idx = (evt->y - (mr.y + 16)) / 20;
                if (idx >= 0 && idx < VOS_CAT_COUNT) {
                    if (idx != s_cat_sel) {
                        s_cat_sel = idx;
                        s_sub_sel = 0;
                    }
                    s_submenu_open = true;
                }
                return true;
            }
            if (s_submenu_open) {
                const vos_app_desc_t *cat_apps[VOS_MAX_APPS];
                int cat_n = collect_cat_apps((vos_app_category_t)s_cat_sel, cat_apps, VOS_MAX_APPS);
                vos_rect_t sr = sub_menu_rect(s_cat_sel, cat_n);
                if (vos_rect_contains(sr, evt->x, evt->y)) {
                    int idx = (evt->y - (sr.y + 3)) / 18;
                    if (idx >= 0 && idx < cat_n) s_sub_sel = idx;
                }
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
                s_submenu_open = s_apps_menu_open;
                s_sub_sel = 0;
                hal_beep(920, 15);
                return true;
            }
            /* Clock/Timer badge click opens Timer */
            if (px >= VOS_SCREEN_W - 36) {
                wm_open_app("timer");
                return true;
            }
            /* WF badge click opens Settings -> Wi-Fi / NTP */
            if (px >= VOS_SCREEN_W - 146 && px < VOS_SCREEN_W - 126) {
                extern void app_settings_open_wifi_tab(void);
                app_settings_open_wifi_tab();
                wm_open_app("settings");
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
                int16_t bw = 54;
                if (tx + bw > VOS_SCREEN_W - 150) break;
                if (px >= tx && px < tx + bw) {
                    bring_to_front_slot(slot);
                    s_apps_menu_open = false;
                    s_submenu_open = false;
                    return true;
                }
                tx = (int16_t)(tx + bw + 2);
            }
            s_apps_menu_open = false;
            s_submenu_open = false;
            return true;
        }

        /* 2. Categorized Apps popup menu click */
        if (s_apps_menu_open) {
            const vos_app_desc_t *cat_apps[VOS_MAX_APPS];
            int cat_n = collect_cat_apps((vos_app_category_t)s_cat_sel, cat_apps, VOS_MAX_APPS);
            if (s_submenu_open) {
                vos_rect_t sr = sub_menu_rect(s_cat_sel, cat_n);
                if (vos_rect_contains(sr, px, py)) {
                    int idx = (py - (sr.y + 3)) / 18;
                    if (idx >= 0 && idx < cat_n) {
                        wm_open_app(cat_apps[idx]->id);
                    }
                    return true;
                }
            }
            vos_rect_t mr = cat_menu_rect();
            if (vos_rect_contains(mr, px, py)) {
                int idx = (py - (mr.y + 16)) / 20;
                if (idx >= 0 && idx < VOS_CAT_COUNT) {
                    s_cat_sel = idx;
                    s_submenu_open = true;
                    s_sub_sel = 0;
                    hal_beep(820, 12);
                }
                return true;
            }
            s_apps_menu_open = false;
            s_submenu_open = false;
        }

        /* 3. Desktop right-click context menu */
        if (s_ctx_menu_open) {
            vos_rect_t cr = { s_ctx_x, s_ctx_y, 118, 76 };
            if (vos_rect_contains(cr, px, py)) {
                int item = (py - (cr.y + 3)) / 18;
                s_ctx_menu_open = false;
                if (item == 0) {
                    wm_set_theme(s_theme_idx + 1);
                    hal_beep(980, 18);
                } else if (item == 1) {
                    wm_open_app("notepad");
                } else if (item == 2) {
                    wm_render();
                    (void)wm_take_screenshot(NULL, 0);
                } else if (item == 3) {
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

            /* Maximize / Restore button [□] to the left of [X] */
            vos_rect_t max_r = { (int16_t)(w->x + w->w - 31), (int16_t)(w->y + 3), 13, 12 };
            if (evt->button == 1 && vos_rect_contains(max_r, px, py)) {
                wm_toggle_maximize(w);
                return true;
            }

            /* Title bar drag (disabled while maximized) */
            vos_rect_t title_r = { (int16_t)(w->x + 2), (int16_t)(w->y + 2), (int16_t)(w->w - 4), VOS_TITLEBAR_H };
            if (evt->button == 1 && vos_rect_contains(title_r, px, py)) {
                if (!w->maximized) {
                    s_drag_slot = slot;
                    s_drag_off_x = (int16_t)(px - w->x);
                    s_drag_off_y = (int16_t)(py - w->y);
                }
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
            if (s_ctx_y + 78 > VOS_SCREEN_H - VOS_TASKBAR_H) {
                s_ctx_y = VOS_SCREEN_H - VOS_TASKBAR_H - 78;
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
    gfx_text(VOS_SCREEN_W - 126, VOS_SCREEN_H - VOS_TASKBAR_H - 22, "V OS / PicoCalc", s_theme.desktop_grid);
    gfx_text(VOS_SCREEN_W - 126, VOS_SCREEN_H - VOS_TASKBAR_H - 12, "F1:Cur  F2:Apps", s_theme.desktop_grid);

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
        /* Soft drop shadow (skip when maximized) */
        if (!w->maximized) {
            gfx_fill_rect((int16_t)(w->x + 3), (int16_t)(w->y + 3), w->w, w->h, vos_rgb(16, 20, 24));
        }

        /* Outer raised frame */
        gfx_panel_raised(w->x, w->y, w->w, w->h, &s_theme, s_theme.window_bg);

        /* Title bar */
        vos_color_t tb = focused ? s_theme.title_active : s_theme.title_inactive;
        gfx_fill_rect((int16_t)(w->x + 2), (int16_t)(w->y + 2), (int16_t)(w->w - 4), VOS_TITLEBAR_H, tb);
        gfx_set_clip((int16_t)(w->x + 4), (int16_t)(w->y + 2), (int16_t)(w->w - 38), VOS_TITLEBAR_H);
        gfx_text((int16_t)(w->x + 6), (int16_t)(w->y + 6), w->title, s_theme.title_text);

        /* Maximize / Restore [□] button */
        gfx_reset_clip();
        int16_t mx = (int16_t)(w->x + w->w - 31);
        int16_t my = (int16_t)(w->y + 3);
        gfx_button(mx, my, 13, 12, "", &s_theme, false, false);
        if (w->maximized) {
            /* Cascaded double-square restore glyph */
            gfx_draw_rect((int16_t)(mx + 4), (int16_t)(my + 2), 6, 5, s_theme.text);
            gfx_fill_rect((int16_t)(mx + 3), (int16_t)(my + 5), 6, 5, s_theme.panel_bg);
            gfx_draw_rect((int16_t)(mx + 3), (int16_t)(my + 5), 6, 5, s_theme.text);
        } else {
            gfx_draw_rect((int16_t)(mx + 3), (int16_t)(my + 3), 7, 6, s_theme.text);
            gfx_hline((int16_t)(mx + 3), (int16_t)(my + 4), 7, s_theme.text);
        }

        /* Close [X] button */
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
        if (tx + bw > VOS_SCREEN_W - 150) break;
        char short_t[7];
        snprintf(short_t, sizeof(short_t), "%.6s", w->title);
        gfx_button(tx, (int16_t)(ty + 2), bw, VOS_TASKBAR_H - 4, short_t, &s_theme, focused, false);
        tx = (int16_t)(tx + bw + 2);
    }

    /* Status tray: [WF] [BT] [CUR/KEY] [BAT%] [HH:MM or TMR] */
    vos_wifi_state_t wfs = vos_net_wifi_state();
    bool wf_on = (wfs == VOS_WIFI_CONNECTED);
    bool wf_busy = (wfs == VOS_WIFI_SCANNING || wfs == VOS_WIFI_CONNECTING) && (((hal_millis() / 500u) & 1u) == 0);
    gfx_panel_sunken(VOS_SCREEN_W - 146, (int16_t)(ty + 3), 20, VOS_TASKBAR_H - 6, &s_theme,
                     (wf_on || wf_busy) ? s_theme.accent : s_theme.panel_bg);
    gfx_text_centered(VOS_SCREEN_W - 146, (int16_t)(ty + 3), 20, VOS_TASKBAR_H - 6,
                      "WF", (wf_on || wf_busy) ? s_theme.title_text : s_theme.text_dim);

    vos_bt_state_t bts = vos_bt_mouse_state();
    bool bt_on = (bts == VOS_BT_CONNECTED);
    bool bt_scan = (bts == VOS_BT_SCANNING) && (((hal_millis() / 500u) & 1u) == 0);
    gfx_panel_sunken(VOS_SCREEN_W - 124, (int16_t)(ty + 3), 20, VOS_TASKBAR_H - 6, &s_theme,
                     (bt_on || bt_scan) ? s_theme.accent : s_theme.panel_bg);
    gfx_text_centered(VOS_SCREEN_W - 124, (int16_t)(ty + 3), 20, VOS_TASKBAR_H - 6,
                      "BT", (bt_on || bt_scan) ? s_theme.title_text : s_theme.text_dim);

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

    char clk_buf[12];
    vos_color_t clk_bg = s_theme.panel_bg;
    vos_color_t clk_fg = s_theme.text;
    if (s_timer_badge[0]) {
        snprintf(clk_buf, sizeof(clk_buf), "%.5s", s_timer_badge);
        if (s_timer_alerting && (((hal_millis() / 500u) & 1u) == 0)) {
            clk_bg = s_theme.danger;
            clk_fg = s_theme.title_text;
        } else {
            clk_bg = s_theme.accent;
            clk_fg = s_theme.title_text;
        }
    } else {
        vos_datetime_t dt;
        if (vos_time_get_local(&dt)) {
            int hr = dt.hour;
            if (!vos_net_get_clock_24h()) {
                hr = hr % 12;
                if (hr == 0) hr = 12;
            }
            snprintf(clk_buf, sizeof(clk_buf), "%02d:%02d", hr, dt.min);
        } else {
            uint32_t secs = hal_millis() / 1000u;
            snprintf(clk_buf, sizeof(clk_buf), "%02u:%02u", (unsigned)((secs / 60u) % 60u), (unsigned)(secs % 60u));
        }
    }
    gfx_panel_sunken(VOS_SCREEN_W - 36, (int16_t)(ty + 3), 34, VOS_TASKBAR_H - 6, &s_theme, clk_bg);
    gfx_text_centered(VOS_SCREEN_W - 36, (int16_t)(ty + 3), 34, VOS_TASKBAR_H - 6, clk_buf, clk_fg);
}

static void draw_menus(void) {
    gfx_reset_clip();

    if (s_apps_menu_open) {
        vos_rect_t mr = cat_menu_rect();
        gfx_fill_rect((int16_t)(mr.x + 3), (int16_t)(mr.y + 3), mr.w, mr.h, vos_rgb(14, 18, 22));
        gfx_panel_raised(mr.x, mr.y, mr.w, mr.h, &s_theme, s_theme.panel_bg);
        gfx_fill_rect((int16_t)(mr.x + 2), (int16_t)(mr.y + 2), (int16_t)(mr.w - 4), 13, s_theme.title_active);
        gfx_text((int16_t)(mr.x + 6), (int16_t)(mr.y + 5), "V OS Apps", s_theme.title_text);

        for (int i = 0; i < VOS_CAT_COUNT; i++) {
            int16_t iy = (int16_t)(mr.y + 16 + i * 20);
            bool sel = (i == s_cat_sel);
            if (sel) {
                gfx_fill_rect((int16_t)(mr.x + 3), iy, (int16_t)(mr.w - 6), 19, s_theme.accent);
            }
            char line[20];
            snprintf(line, sizeof(line), "%-9s >", CAT_NAMES[i]);
            gfx_text((int16_t)(mr.x + 7), (int16_t)(iy + 6), line, sel ? s_theme.title_text : s_theme.text);
        }

        if (s_submenu_open) {
            const vos_app_desc_t *cat_apps[VOS_MAX_APPS];
            int cat_n = collect_cat_apps((vos_app_category_t)s_cat_sel, cat_apps, VOS_MAX_APPS);
            vos_rect_t sr = sub_menu_rect(s_cat_sel, cat_n);
            gfx_fill_rect((int16_t)(sr.x + 3), (int16_t)(sr.y + 3), sr.w, sr.h, vos_rgb(14, 18, 22));
            gfx_panel_raised(sr.x, sr.y, sr.w, sr.h, &s_theme, s_theme.panel_bg);

            if (cat_n == 0) {
                gfx_text((int16_t)(sr.x + 8), (int16_t)(sr.y + 7), "(None yet)", s_theme.text_dim);
            } else {
                if (s_sub_sel >= cat_n) s_sub_sel = cat_n - 1;
                for (int i = 0; i < cat_n; i++) {
                    int16_t iy = (int16_t)(sr.y + 3 + i * 18);
                    bool sel = (i == s_sub_sel);
                    if (sel) {
                        gfx_fill_rect((int16_t)(sr.x + 3), iy, (int16_t)(sr.w - 6), 17, s_theme.accent);
                    }
                    char line[20];
                    snprintf(line, sizeof(line), "%.14s", cat_apps[i]->name);
                    gfx_text((int16_t)(sr.x + 7), (int16_t)(iy + 5), line, sel ? s_theme.title_text : s_theme.text);
                }
            }
        }
    }

    if (s_ctx_menu_open) {
        static const char *ITEMS[4] = { "Next Theme", "New Text Pad", "Screenshot", "System Info" };
        gfx_panel_raised(s_ctx_x, s_ctx_y, 118, 76, &s_theme, s_theme.panel_bg);
        for (int i = 0; i < 4; i++) {
            gfx_text((int16_t)(s_ctx_x + 8), (int16_t)(s_ctx_y + 7 + i * 18), ITEMS[i], s_theme.text);
        }
    }
}

void wm_render(void) {
    draw_desktop();
    draw_windows();
    draw_taskbar();
    draw_menus();
    modal_render(&s_theme);

    if (s_toast_visible) {
        if ((int32_t)(hal_millis() - s_toast_until_ms) >= 0) {
            s_toast_visible = false;
        } else {
            int16_t tw = (int16_t)(strlen(s_toast_text) * 8 + 16);
            if (tw < 120) tw = 120;
            if (tw > VOS_SCREEN_W - 12) tw = VOS_SCREEN_W - 12;
            int16_t tx = (int16_t)((VOS_SCREEN_W - tw) / 2);
            int16_t ty = 6;
            gfx_reset_clip();
            gfx_fill_rect((int16_t)(tx + 2), (int16_t)(ty + 2), tw, 18, vos_rgb(10, 12, 16));
            gfx_panel_raised(tx, ty, tw, 18, &s_theme, s_toast_err ? s_theme.danger : s_theme.accent);
            gfx_text_centered(tx, ty, tw, 18, s_toast_text, s_theme.title_text);
        }
    }

    int16_t px = 0, py = 0;
    bool cm = false;
    hal_get_pointer(&px, &py, &cm);
    gfx_reset_clip();
    gfx_draw_cursor(px, py, cm);

    s_dirty = false;
    s_last_half_sec = hal_millis() / 500u;
    s_last_px = px;
    s_last_py = py;
    s_last_cm = cm;
    s_last_bt = vos_bt_mouse_state();
    s_last_wifi = vos_net_wifi_state();
    s_last_ntp = vos_net_ntp_state();
}
