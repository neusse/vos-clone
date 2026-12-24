#include "cc/vos_cc.h"
#include "core/vos_fs.h"

#ifndef VOS_TESTS
#include "apps/apps.h"
#include "core/vos_ftp.h"
#include "core/vos_net.h"
#include "gui/gfx.h"
#include "gui/wm.h"
#include "hal/hal.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static vos_cc_print_fn s_out_fn = NULL;
static void           *s_out_ctx = NULL;
static bool            s_abort_req = false;
static uint32_t        s_rng_state = 0x564F5343u; /* 'VOSC' */

#ifndef VOS_TESTS
/* Immediate-mode V OS C-App Window state */
typedef struct {
    bool    open;
    char    title[32];
    int16_t wx, wy, ww, wh;
    int16_t cx, cy, cw, ch;

    int16_t ptr_x, ptr_y;
    bool    mouse_down;
    bool    mouse_clicked; /* Edge-triggered left click inside client area this frame */
    bool    dragging;
    int16_t drag_off_x, drag_off_y;

    uint16_t last_key;

    /* Cursor backing store so cursor never smears persistent C canvases */
    uint16_t cursor_save[16 * 16];
    int16_t  cursor_save_x;
    int16_t  cursor_save_y;
    bool     cursor_saved;
} cc_ui_t;

static cc_ui_t s_ui;

static void ui_recalc_client(void) {
    s_ui.cx = (int16_t)(s_ui.wx + 3);
    s_ui.cy = (int16_t)(s_ui.wy + VOS_TITLEBAR_H + 2);
    s_ui.cw = (int16_t)(s_ui.ww - 6);
    s_ui.ch = (int16_t)(s_ui.wh - VOS_TITLEBAR_H - 5);
}

static void ui_draw_chrome(void) {
    const vos_theme_t *th = wm_get_theme();
    gfx_reset_clip();
    /* Outer raised bevel without clobbering client interior when called on present */
    gfx_hline(s_ui.wx, s_ui.wy, s_ui.ww, th->border_light);
    gfx_vline(s_ui.wx, s_ui.wy, s_ui.wh, th->border_light);
    gfx_hline(s_ui.wx, (int16_t)(s_ui.wy + s_ui.wh - 1), s_ui.ww, th->border_dark);
    gfx_vline((int16_t)(s_ui.wx + s_ui.ww - 1), s_ui.wy, s_ui.wh, th->border_dark);
    gfx_draw_rect((int16_t)(s_ui.wx + 1), (int16_t)(s_ui.wy + 1),
                  (int16_t)(s_ui.ww - 2), (int16_t)(s_ui.wh - 2), th->panel_bg);
    gfx_draw_rect((int16_t)(s_ui.wx + 2), (int16_t)(s_ui.wy + 2),
                  (int16_t)(s_ui.ww - 4), (int16_t)(s_ui.wh - 4), th->border_dark);

    /* Active titlebar */
    gfx_fill_rect((int16_t)(s_ui.wx + 2), (int16_t)(s_ui.wy + 2),
                  (int16_t)(s_ui.ww - 4), (int16_t)(VOS_TITLEBAR_H - 2), th->title_active);
    gfx_text((int16_t)(s_ui.wx + 6), (int16_t)(s_ui.wy + 5), s_ui.title, th->title_text);

    /* Close [x] button */
    int16_t bx = (int16_t)(s_ui.wx + s_ui.ww - 15);
    int16_t by = (int16_t)(s_ui.wy + 3);
    gfx_panel_raised(bx, by, 12, 12, th, th->panel_bg);
    gfx_text((int16_t)(bx + 3), (int16_t)(by + 2), "x", th->text);

    gfx_set_clip(s_ui.cx, s_ui.cy, s_ui.cw, s_ui.ch);
}

static void ui_save_and_draw_cursor(void) {
    uint16_t *fb = hal_framebuffer();
    if (!fb) return;
    s_ui.cursor_save_x = s_ui.ptr_x;
    s_ui.cursor_save_y = s_ui.ptr_y;
    for (int dy = 0; dy < 16; dy++) {
        int py = s_ui.cursor_save_y + dy;
        for (int dx = 0; dx < 16; dx++) {
            int px = s_ui.cursor_save_x + dx;
            uint16_t c = 0;
            if (px >= 0 && px < VOS_SCREEN_W && py >= 0 && py < VOS_SCREEN_H) {
                c = fb[py * VOS_SCREEN_W + px];
            }
            s_ui.cursor_save[dy * 16 + dx] = c;
        }
    }
    s_ui.cursor_saved = true;
    bool cur_mode = false;
    hal_get_pointer(NULL, NULL, &cur_mode);
    gfx_reset_clip();
    gfx_draw_cursor(s_ui.ptr_x, s_ui.ptr_y, cur_mode);
}

static void ui_restore_cursor(void) {
    if (!s_ui.cursor_saved) return;
    uint16_t *fb = hal_framebuffer();
    if (fb) {
        for (int dy = 0; dy < 16; dy++) {
            int py = s_ui.cursor_save_y + dy;
            if (py < 0 || py >= VOS_SCREEN_H) continue;
            for (int dx = 0; dx < 16; dx++) {
                int px = s_ui.cursor_save_x + dx;
                if (px < 0 || px >= VOS_SCREEN_W) continue;
                fb[py * VOS_SCREEN_W + px] = s_ui.cursor_save[dy * 16 + dx];
            }
        }
    }
    s_ui.cursor_saved = false;
}
#endif /* !VOS_TESTS */

void vos_cc_rt_begin(vos_cc_print_fn out_fn, void *out_ctx) {
    s_out_fn = out_fn;
    s_out_ctx = out_ctx;
    s_abort_req = false;
#ifndef VOS_TESTS
    memset(&s_ui, 0, sizeof(s_ui));
    s_ui.ptr_x = VOS_SCREEN_W / 2;
    s_ui.ptr_y = VOS_SCREEN_H / 2;
    s_rng_state ^= hal_millis() * 2654435761u;
#endif
}

void vos_cc_rt_end(void) {
#ifndef VOS_TESTS
    if (s_ui.open) {
        vos_cc_api_ui_close();
    }
#endif
    s_out_fn = NULL;
    s_out_ctx = NULL;
    s_abort_req = false;
}

void vos_cc_puts_raw(const char *s) {
    if (!s || !s[0]) return;
    if (s_out_fn) {
        s_out_fn(s, s_out_ctx);
    } else {
        fputs(s, stdout);
    }
}

int vos_cc_vprintf(const char *fmt, va_list ap) {
    static char buf[512];
    if (!fmt) return 0;
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    if (n > 0) {
        vos_cc_puts_raw(buf);
    }
    return n;
}

int vos_cc_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vos_cc_vprintf(fmt, ap);
    va_end(ap);
    return n;
}

bool vos_cc_abort_requested(void) {
    return s_abort_req;
}

void vos_cc_request_abort(void) {
    s_abort_req = true;
}

/* ---------------- System, Audio & Storage C API ---------------- */
int vos_cc_api_millis(void) {
#ifndef VOS_TESTS
    return (int)hal_millis();
#else
    return 0;
#endif
}

void vos_cc_api_sleep(int ms) {
    if (ms <= 0) return;
#ifndef VOS_TESTS
    uint32_t start = hal_millis();
    while ((int)(hal_millis() - start) < ms) {
        vos_fs_poll();
        vos_net_poll();
        vos_ftp_poll();
        app_timer_tick();
        if (!s_ui.open) {
            vos_event_t evt;
            while (hal_poll_event(&evt)) {
                if (evt.type == VOS_EVT_QUIT) {
                    s_abort_req = true;
                    return;
                }
                if (evt.type == VOS_EVT_KEY_DOWN) {
                    if (evt.key == 0x03u ||
                        ((evt.mods & 2u) && (evt.key == 'c' || evt.key == 'C'))) {
                        s_abort_req = true;
                        return;
                    }
                    if (evt.key == VOS_KEY_F5 || evt.key == VOS_KEY_F10 || evt.key == 0x8Au) {
                        (void)wm_take_screenshot(NULL, 0);
                    }
                }
            }
        }
        hal_sleep_ms(2);
    }
#else
    (void)ms;
#endif
}

void vos_cc_api_beep(int freq_hz, int ms) {
#ifndef VOS_TESTS
    if (freq_hz > 0 && ms > 0) {
        if (ms > 2000) ms = 2000;
        hal_beep((uint16_t)freq_hz, (uint16_t)ms);
    }
#else
    (void)freq_hz; (void)ms;
#endif
}

int vos_cc_api_battery(void) {
#ifndef VOS_TESTS
    vos_hw_info_t hw;
    hal_get_hw_info(&hw);
    return hw.battery_percent;
#else
    return 100;
#endif
}

int vos_cc_api_wifi_ok(void) {
#ifndef VOS_TESTS
    return (vos_net_wifi_state() == VOS_WIFI_CONNECTED) ? 1 : 0;
#else
    return 0;
#endif
}

int vos_cc_api_rand(void) {
    uint32_t x = s_rng_state;
    if (x == 0) x = 0x564F5343u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s_rng_state = x;
    return (int)(x & 0x7FFFFFFFu);
}

int vos_cc_api_read_file(const char *path, char *buf, int max_len) {
    if (!path || !buf || max_len <= 0) return -1;
    vos_file_t *f = NULL;
    if (vos_fs_open(path, VOS_FS_READ, &f) != VOS_FS_OK) return -1;
    size_t got = 0;
    vos_fs_err_t err = vos_fs_read(f, buf, (size_t)(max_len - 1), &got);
    vos_fs_close(f);
    if (err != VOS_FS_OK) return -1;
    buf[got] = '\0';
    return (int)got;
}

int vos_cc_api_write_file(const char *path, const char *buf, int len) {
    if (!path || !buf || len < 0) return -1;
    vos_file_t *f = NULL;
    if (vos_fs_open(path, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f) != VOS_FS_OK) {
        return -1;
    }
    size_t written = 0;
    vos_fs_err_t err = vos_fs_write(f, buf, (size_t)len, &written);
    vos_fs_close(f);
    return (err == VOS_FS_OK) ? (int)written : -1;
}

int vos_cc_api_screenshot(void) {
#ifndef VOS_TESTS
    return wm_take_screenshot(NULL, 0) ? 1 : 0;
#else
    return 0;
#endif
}

/* ---------------- Interactive UI Window & Graphics C API ---------------- */
int vos_cc_api_ui_open(const char *title, int w, int h) {
#ifndef VOS_TESTS
    if (w < 100) w = 100;
    if (w > VOS_SCREEN_W - 8) w = VOS_SCREEN_W - 8;
    if (h < 80) h = 80;
    if (h > VOS_SCREEN_H - VOS_TASKBAR_H - 8) h = VOS_SCREEN_H - VOS_TASKBAR_H - 8;

    s_ui.ww = (int16_t)w;
    s_ui.wh = (int16_t)h;
    s_ui.wx = (int16_t)((VOS_SCREEN_W - w) / 2);
    s_ui.wy = (int16_t)((VOS_SCREEN_H - VOS_TASKBAR_H - h) / 2);
    snprintf(s_ui.title, sizeof(s_ui.title), "%s", (title && title[0]) ? title : "C App");
    ui_recalc_client();

    s_ui.open = true;
    s_ui.mouse_down = false;
    s_ui.mouse_clicked = false;
    s_ui.dragging = false;
    s_ui.last_key = 0;
    s_ui.cursor_saved = false;

    wm_render();
    gfx_reset_clip();
    gfx_panel_raised(s_ui.wx, s_ui.wy, s_ui.ww, s_ui.wh, wm_get_theme(), wm_get_theme()->panel_bg);
    ui_draw_chrome();
    gfx_fill_rect(s_ui.cx, s_ui.cy, s_ui.cw, s_ui.ch, wm_get_theme()->panel_bg);
    return 1;
#else
    (void)title; (void)w; (void)h;
    return 1;
#endif
}

void vos_cc_api_ui_close(void) {
#ifndef VOS_TESTS
    if (!s_ui.open) return;
    ui_restore_cursor();
    s_ui.open = false;
    s_ui.dragging = false;
    gfx_reset_clip();
    wm_mark_dirty();
    wm_render();
    hal_present();
#endif
}

int vos_cc_api_ui_running(void) {
#ifndef VOS_TESTS
    if (!s_ui.open || s_abort_req) return 0;

    s_ui.mouse_clicked = false;
    vos_fs_poll();
    vos_net_poll();
    vos_ftp_poll();
    app_timer_tick();

    vos_event_t evt;
    while (hal_poll_event(&evt)) {
        if (evt.type == VOS_EVT_QUIT) {
            s_ui.open = false;
            s_abort_req = true;
            return 0;
        }
        if (evt.type == VOS_EVT_KEY_DOWN) {
            if (evt.key == VOS_KEY_ESC || evt.key == 0x1Bu || evt.key == 0x03u ||
                ((evt.mods & 2u) && (evt.key == 'c' || evt.key == 'C'))) {
                s_ui.open = false;
                return 0;
            }
            if (evt.key == VOS_KEY_F5 || evt.key == VOS_KEY_F10 || evt.key == 0x8Au) {
                (void)wm_take_screenshot(NULL, 0);
                continue;
            }
            s_ui.last_key = evt.key;
        } else if (evt.type == VOS_EVT_MOUSE_MOVE) {
            s_ui.ptr_x = evt.x;
            s_ui.ptr_y = evt.y;
            if (s_ui.dragging) {
                int16_t nx = (int16_t)(evt.x - s_ui.drag_off_x);
                int16_t ny = (int16_t)(evt.y - s_ui.drag_off_y);
                if (nx < 0) nx = 0;
                if (ny < 0) ny = 0;
                if (nx + s_ui.ww > VOS_SCREEN_W) nx = (int16_t)(VOS_SCREEN_W - s_ui.ww);
                if (ny + s_ui.wh > VOS_SCREEN_H - VOS_TASKBAR_H) {
                    ny = (int16_t)(VOS_SCREEN_H - VOS_TASKBAR_H - s_ui.wh);
                }
                if (nx != s_ui.wx || ny != s_ui.wy) {
                    s_ui.wx = nx;
                    s_ui.wy = ny;
                    ui_recalc_client();
                    wm_render();
                    gfx_reset_clip();
                    gfx_panel_raised(s_ui.wx, s_ui.wy, s_ui.ww, s_ui.wh,
                                     wm_get_theme(), wm_get_theme()->panel_bg);
                    ui_draw_chrome();
                }
            }
        } else if (evt.type == VOS_EVT_MOUSE_DOWN) {
            s_ui.ptr_x = evt.x;
            s_ui.ptr_y = evt.y;
            if (evt.button == 1) {
                vos_rect_t r_close = {
                    (int16_t)(s_ui.wx + s_ui.ww - 16), (int16_t)(s_ui.wy + 2), 14, 14
                };
                vos_rect_t r_title = {
                    s_ui.wx, s_ui.wy, s_ui.ww, VOS_TITLEBAR_H
                };
                if (vos_rect_contains(r_close, evt.x, evt.y)) {
                    s_ui.open = false;
                    return 0;
                }
                if (vos_rect_contains(r_title, evt.x, evt.y)) {
                    s_ui.dragging = true;
                    s_ui.drag_off_x = (int16_t)(evt.x - s_ui.wx);
                    s_ui.drag_off_y = (int16_t)(evt.y - s_ui.wy);
                } else {
                    s_ui.mouse_down = true;
                    s_ui.mouse_clicked = true;
                }
            }
        } else if (evt.type == VOS_EVT_MOUSE_UP) {
            s_ui.ptr_x = evt.x;
            s_ui.ptr_y = evt.y;
            if (evt.button == 1) {
                s_ui.mouse_down = false;
                s_ui.dragging = false;
            }
        }
    }
    return s_ui.open ? 1 : 0;
#else
    return 0;
#endif
}

void vos_cc_api_ui_present(void) {
#ifndef VOS_TESTS
    if (!s_ui.open) return;
    ui_draw_chrome();
    ui_save_and_draw_cursor();
    hal_present();
    ui_restore_cursor();
    gfx_set_clip(s_ui.cx, s_ui.cy, s_ui.cw, s_ui.ch);
#endif
}

int vos_cc_api_win_w(void) {
#ifndef VOS_TESTS
    return s_ui.open ? (int)s_ui.cw : VOS_SCREEN_W;
#else
    return 200;
#endif
}

int vos_cc_api_win_h(void) {
#ifndef VOS_TESTS
    return s_ui.open ? (int)s_ui.ch : VOS_SCREEN_H;
#else
    return 160;
#endif
}

int vos_cc_api_rgb(int r, int g, int b) {
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return (int)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

void vos_cc_api_clear(int color) {
#ifndef VOS_TESTS
    if (!s_ui.open) return;
    gfx_set_clip(s_ui.cx, s_ui.cy, s_ui.cw, s_ui.ch);
    gfx_fill_rect(s_ui.cx, s_ui.cy, s_ui.cw, s_ui.ch, (vos_color_t)color);
#else
    (void)color;
#endif
}

void vos_cc_api_pixel(int x, int y, int color) {
#ifndef VOS_TESTS
    if (!s_ui.open) return;
    gfx_pixel((int16_t)(s_ui.cx + x), (int16_t)(s_ui.cy + y), (vos_color_t)color);
#else
    (void)x; (void)y; (void)color;
#endif
}

void vos_cc_api_line(int x0, int y0, int x1, int y1, int color) {
#ifndef VOS_TESTS
    if (!s_ui.open) return;
    gfx_line((int16_t)(s_ui.cx + x0), (int16_t)(s_ui.cy + y0),
             (int16_t)(s_ui.cx + x1), (int16_t)(s_ui.cy + y1), (vos_color_t)color);
#else
    (void)x0; (void)y0; (void)x1; (void)y1; (void)color;
#endif
}

void vos_cc_api_rect(int x, int y, int w, int h, int color) {
#ifndef VOS_TESTS
    if (!s_ui.open) return;
    gfx_draw_rect((int16_t)(s_ui.cx + x), (int16_t)(s_ui.cy + y),
                  (int16_t)w, (int16_t)h, (vos_color_t)color);
#else
    (void)x; (void)y; (void)w; (void)h; (void)color;
#endif
}

void vos_cc_api_fill_rect(int x, int y, int w, int h, int color) {
#ifndef VOS_TESTS
    if (!s_ui.open) return;
    gfx_fill_rect((int16_t)(s_ui.cx + x), (int16_t)(s_ui.cy + y),
                  (int16_t)w, (int16_t)h, (vos_color_t)color);
#else
    (void)x; (void)y; (void)w; (void)h; (void)color;
#endif
}

void vos_cc_api_circle(int cx, int cy, int r, int color) {
#ifndef VOS_TESTS
    if (!s_ui.open || r < 0) return;
    int x = r, y = 0, err = 1 - r;
    vos_color_t col = (vos_color_t)color;
    while (x >= y) {
        gfx_pixel((int16_t)(s_ui.cx + cx + x), (int16_t)(s_ui.cy + cy + y), col);
        gfx_pixel((int16_t)(s_ui.cx + cx + y), (int16_t)(s_ui.cy + cy + x), col);
        gfx_pixel((int16_t)(s_ui.cx + cx - y), (int16_t)(s_ui.cy + cy + x), col);
        gfx_pixel((int16_t)(s_ui.cx + cx - x), (int16_t)(s_ui.cy + cy + y), col);
        gfx_pixel((int16_t)(s_ui.cx + cx - x), (int16_t)(s_ui.cy + cy - y), col);
        gfx_pixel((int16_t)(s_ui.cx + cx - y), (int16_t)(s_ui.cy + cy - x), col);
        gfx_pixel((int16_t)(s_ui.cx + cx + y), (int16_t)(s_ui.cy + cy - x), col);
        gfx_pixel((int16_t)(s_ui.cx + cx + x), (int16_t)(s_ui.cy + cy - y), col);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
#else
    (void)cx; (void)cy; (void)r; (void)color;
#endif
}

void vos_cc_api_fill_circle(int cx, int cy, int r, int color) {
#ifndef VOS_TESTS
    if (!s_ui.open || r < 0) return;
    int x = r, y = 0, err = 1 - r;
    vos_color_t col = (vos_color_t)color;
    while (x >= y) {
        gfx_hline((int16_t)(s_ui.cx + cx - x), (int16_t)(s_ui.cy + cy + y), (int16_t)(2 * x + 1), col);
        gfx_hline((int16_t)(s_ui.cx + cx - x), (int16_t)(s_ui.cy + cy - y), (int16_t)(2 * x + 1), col);
        gfx_hline((int16_t)(s_ui.cx + cx - y), (int16_t)(s_ui.cy + cy + x), (int16_t)(2 * y + 1), col);
        gfx_hline((int16_t)(s_ui.cx + cx - y), (int16_t)(s_ui.cy + cy - x), (int16_t)(2 * y + 1), col);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
#else
    (void)cx; (void)cy; (void)r; (void)color;
#endif
}

void vos_cc_api_text(int x, int y, const char *s, int color) {
#ifndef VOS_TESTS
    if (!s_ui.open || !s) return;
    gfx_text((int16_t)(s_ui.cx + x), (int16_t)(s_ui.cy + y), s, (vos_color_t)color);
#else
    (void)x; (void)y; (void)s; (void)color;
#endif
}

void vos_cc_api_panel(int x, int y, int w, int h, int sunken) {
#ifndef VOS_TESTS
    if (!s_ui.open) return;
    const vos_theme_t *th = wm_get_theme();
    if (sunken) {
        gfx_panel_sunken((int16_t)(s_ui.cx + x), (int16_t)(s_ui.cy + y),
                         (int16_t)w, (int16_t)h, th, th->field_bg);
    } else {
        gfx_panel_raised((int16_t)(s_ui.cx + x), (int16_t)(s_ui.cy + y),
                         (int16_t)w, (int16_t)h, th, th->panel_bg);
    }
#else
    (void)x; (void)y; (void)w; (void)h; (void)sunken;
#endif
}

int vos_cc_api_button(int x, int y, int w, int h, const char *label) {
#ifndef VOS_TESTS
    if (!s_ui.open) return 0;
    const vos_theme_t *th = wm_get_theme();
    int16_t bx = (int16_t)(s_ui.cx + x);
    int16_t by = (int16_t)(s_ui.cy + y);
    vos_rect_t r = { bx, by, (int16_t)w, (int16_t)h };
    bool hover = vos_rect_contains(r, s_ui.ptr_x, s_ui.ptr_y);
    bool pressed = hover && s_ui.mouse_down;
    gfx_button(bx, by, (int16_t)w, (int16_t)h, label ? label : "", th, pressed, hover);
    return (hover && s_ui.mouse_clicked) ? 1 : 0;
#else
    (void)x; (void)y; (void)w; (void)h; (void)label;
    return 0;
#endif
}

int vos_cc_api_mouse_x(void) {
#ifndef VOS_TESTS
    return s_ui.open ? (int)(s_ui.ptr_x - s_ui.cx) : 0;
#else
    return 0;
#endif
}

int vos_cc_api_mouse_y(void) {
#ifndef VOS_TESTS
    return s_ui.open ? (int)(s_ui.ptr_y - s_ui.cy) : 0;
#else
    return 0;
#endif
}

int vos_cc_api_mouse_down(void) {
#ifndef VOS_TESTS
    return (s_ui.open && s_ui.mouse_down) ? 1 : 0;
#else
    return 0;
#endif
}

int vos_cc_api_mouse_clicked(void) {
#ifndef VOS_TESTS
    return (s_ui.open && s_ui.mouse_clicked) ? 1 : 0;
#else
    return 0;
#endif
}

int vos_cc_api_key(void) {
#ifndef VOS_TESTS
    if (!s_ui.open) return 0;
    uint16_t k = s_ui.last_key;
    s_ui.last_key = 0;
    return (int)k;
#else
    return 0;
#endif
}
