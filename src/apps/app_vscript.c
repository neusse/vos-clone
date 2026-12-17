#include "apps/apps.h"
#include "core/vos_fs.h"
#include "gui/gfx.h"
#include "gui/modal.h"
#include "vscript/vscript.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VS_SRC_MAX    4096
#define VS_ARENA_SIZE (2u * 1024u * 1024u)

static const char *DEMO_NAMES[4] = { "counter.vs", "bounce.vs", "shapes.vs", "draw.vs" };

static const char *DEMO_SOURCES[4] = {
    /* 0: Counter */
    "app \"Counter\"\n"
    "window 220, 140\n"
    "var n = 0\n"
    "label info at 16, 16 text \"Count: 0\"\n"
    "button plus at 16, 54 size 90, 36 text \"+1\"\n"
    "button rst at 114, 54 size 90, 36 text \"Reset\"\n"
    "on click plus\n"
    "  n = n + 1\n"
    "  info.text = \"Count: \" + n\n"
    "end\n"
    "on click rst\n"
    "  n = 0\n"
    "  info.text = \"Count: 0\"\n"
    "end\n",

    /* 1: Bounce */
    "app \"Bounce\"\n"
    "window 240, 160\n"
    "var x = 20\n"
    "var y = 20\n"
    "var vx = 5\n"
    "var vy = 4\n"
    "box ball at 20, 20 size 22, 22 bg 0xFF4040\n"
    "label pos at 8, 138 text \"Bouncing...\"\n"
    "on timer 33\n"
    "  x = x + vx\n"
    "  y = y + vy\n"
    "  if x <= 4 or x >= 214\n"
    "    vx = -vx\n"
    "  end\n"
    "  if y <= 4 or y >= 114\n"
    "    vy = -vy\n"
    "  end\n"
    "  ball.x = x\n"
    "  ball.y = y\n"
    "  pos.text = \"x=\" + x + \" y=\" + y\n"
    "end\n",

    /* 2: Shapes */
    "app \"Shapes\"\n"
    "window 240, 180\n"
    "canvas c at 8, 8 size 224, 144 bg 0x101824\n"
    "fillrect(c, 16, 16, 70, 50, 0x3080FF)\n"
    "rect(c, 16, 16, 70, 50, 0xFFFFFF)\n"
    "fillcircle(c, 150, 56, 34, 0xFF8800)\n"
    "circle(c, 150, 56, 38, 0xFFE066)\n"
    "line(c, 14, 118, 210, 118, 0x40FF80, 3)\n"
    "drawtext(c, 22, 124, \"VScript OK!\", 0xFFFFFF, 14)\n",

    /* 3: Draw */
    "app \"Draw\"\n"
    "window 240, 180\n"
    "var col = 0x0040FF\n"
    "canvas pad at 6, 30 size 228, 138 bg 0xFFFFFF\n"
    "button clr at 6, 4 size 54, 22 text \"Clear\"\n"
    "button red at 66, 4 size 44, 22 text \"Red\" bg 0xFF4040\n"
    "button blu at 116, 4 size 44, 22 text \"Blue\" bg 0x3070FF\n"
    "on click clr\n"
    "  cls(pad)\n"
    "end\n"
    "on click red\n"
    "  col = 0xE02020\n"
    "end\n"
    "on click blu\n"
    "  col = 0x0040FF\n"
    "end\n"
    "on mouse down\n"
    "  fillcircle(pad, mousex(pad), mousey(pad), 3, col)\n"
    "end\n"
    "on mouse move\n"
    "  if mousedown()\n"
    "    fillcircle(pad, mousex(pad), mousey(pad), 3, col)\n"
    "  end\n"
    "end\n"
};

typedef struct {
    char path[VOS_FS_MAX_PATH];
    char src[VS_SRC_MAX];
    size_t src_len;
    int demo_idx;
    bool running_view;
    int scroll_x;
    int scroll_y;
    int focused_btn;
    char status[40];

    vscript_vm_t *vm;
    uint8_t *arena;
} vs_app_state_t;

static vs_app_state_t s_vs;
static bool s_vs_inited = false;

static void vs_ensure_arena(void) {
    if (s_vs.arena) return;
    s_vs.arena = (uint8_t *)hal_psram_alloc(VS_ARENA_SIZE);
    if (s_vs.arena) {
        s_vs.vm = vscript_create(s_vs.arena, VS_ARENA_SIZE, hal_millis);
    }
}

static void vs_load_demo(int idx) {
    s_vs.demo_idx = idx % 4;
    snprintf(s_vs.path, sizeof(s_vs.path), "/Apps/%s", DEMO_NAMES[s_vs.demo_idx]);
    snprintf(s_vs.src, sizeof(s_vs.src), "%s", DEMO_SOURCES[s_vs.demo_idx]);
    s_vs.src_len = strlen(s_vs.src);
    s_vs.running_view = false;
    snprintf(s_vs.status, sizeof(s_vs.status), "Demo: %s", DEMO_NAMES[s_vs.demo_idx]);
}

static void vs_start_script(void) {
    vs_ensure_arena();
    if (!s_vs.vm) {
        snprintf(s_vs.status, sizeof(s_vs.status), "No PSRAM arena!");
        hal_beep(220, 60);
        return;
    }

    const char *base = strrchr(s_vs.path, '/');
    base = base ? base + 1 : s_vs.path;
    if (!vscript_load(s_vs.vm, s_vs.src, base)) {
        snprintf(s_vs.status, sizeof(s_vs.status), "L%d: %.28s",
                 vscript_error_line(s_vs.vm), vscript_error_msg(s_vs.vm));
        s_vs.running_view = false;
        hal_beep(240, 60);
        return;
    }

    s_vs.running_view = true;
    s_vs.scroll_x = 0;
    s_vs.scroll_y = 0;
    s_vs.focused_btn = -1;
    snprintf(s_vs.status, sizeof(s_vs.status), "Running");

    /* Run initial step so window/widgets/pointer usage are known immediately */
    (void)vscript_step(s_vs.vm, 256);
    if (vscript_uses_pointer(s_vs.vm)) {
        hal_set_cursor_mode(true);
    }
    hal_beep(1175, 20);
}

static void vs_save_file(void) {
    if (!vos_fs_is_mounted()) {
        snprintf(s_vs.status, sizeof(s_vs.status), "No SD Card");
        hal_beep(260, 40);
        return;
    }
    (void)vos_fs_mkdir("/Apps");
    vos_file_t *f = NULL;
    if (vos_fs_open(s_vs.path, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f) == VOS_FS_OK) {
        size_t w = 0;
        vos_fs_err_t err = vos_fs_write(f, s_vs.src, s_vs.src_len, &w);
        vos_fs_close(f);
        if (err == VOS_FS_OK) {
            snprintf(s_vs.status, sizeof(s_vs.status), "Saved %.30s", s_vs.path);
            hal_beep(1046, 20);
            return;
        }
    }
    snprintf(s_vs.status, sizeof(s_vs.status), "Save failed");
    hal_beep(260, 40);
}

void app_vscript_open_file(const char *path, bool auto_run) {
    if (!s_vs_inited) {
        vs_load_demo(0);
        s_vs_inited = true;
    }
    if (path && path[0]) {
        snprintf(s_vs.path, sizeof(s_vs.path), "%s", path);
        s_vs.src[0] = '\0';
        s_vs.src_len = 0;
        vos_file_t *f = NULL;
        if (vos_fs_is_mounted() && vos_fs_open(path, VOS_FS_READ, &f) == VOS_FS_OK) {
            size_t n = 0;
            if (vos_fs_read(f, s_vs.src, VS_SRC_MAX - 1, &n) == VOS_FS_OK) {
                s_vs.src[n] = '\0';
                s_vs.src_len = n;
                snprintf(s_vs.status, sizeof(s_vs.status), "Loaded %.20s", path);
            }
            vos_fs_close(f);
        }
    }
    s_vs.running_view = false;
    if (auto_run) {
        vs_start_script();
    }
}

static void vs_open(vos_window_t *win) {
    if (!s_vs_inited) {
        vs_load_demo(0);
        s_vs_inited = true;
    }
    win->user_data = &s_vs;
}

static void vs_close(vos_window_t *win) {
    (void)win;
    if (s_vs.vm && s_vs.running_view) {
        vscript_stop(s_vs.vm);
    }
    s_vs.running_view = false;
}

static void draw_vscript_runner(int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    /* Advance VM cooperatively (256 ops per render tick) */
    if (s_vs.vm) {
        vscript_status_t st = vscript_step(s_vs.vm, 256);
        if (st == VS_STATUS_ERROR) {
            snprintf(s_vs.status, sizeof(s_vs.status), "ERR L%d: %.24s",
                     vscript_error_line(s_vs.vm), vscript_error_msg(s_vs.vm));
        } else if (st == VS_STATUS_FINISHED) {
            snprintf(s_vs.status, sizeof(s_vs.status), "%.20s (done)", vscript_title(s_vs.vm));
        } else if (st == VS_STATUS_STOPPED) {
            snprintf(s_vs.status, sizeof(s_vs.status), "%.20s (stop)", vscript_title(s_vs.vm));
        } else {
            snprintf(s_vs.status, sizeof(s_vs.status), "%.24s", vscript_title(s_vs.vm));
        }
    }

    /* Runner control strip */
    gfx_button((int16_t)(cx + 3), (int16_t)(cy + 2), 38, 15, "Edit", th, false, false);
    gfx_button((int16_t)(cx + 44), (int16_t)(cy + 2), 38, 15, "Stop", th, false, false);
    gfx_text((int16_t)(cx + 86), (int16_t)(cy + 6), s_vs.status, th->text_dim);

    /* Clipped script viewport */
    int16_t vx = (int16_t)(cx + 2);
    int16_t vy = (int16_t)(cy + 20);
    int16_t vw = (int16_t)(cw - 4);
    int16_t vh = (int16_t)(ch - 22);
    gfx_panel_sunken(vx, vy, vw, vh, th, th->window_bg);
    gfx_set_clip((int16_t)(vx + 1), (int16_t)(vy + 1), (int16_t)(vw - 2), (int16_t)(vh - 2));

    if (!s_vs.vm) return;

    /* 1. Console overlay behind widgets */
    bool con_on = false;
    const char *con = vscript_console(s_vs.vm, &con_on);
    if (con_on) {
        gfx_fill_rect((int16_t)(vx + 1), (int16_t)(vy + 1), (int16_t)(vw - 2), (int16_t)(vh - 2), vos_rgb(10, 12, 10));
        gfx_text((int16_t)(vx + 4 - s_vs.scroll_x), (int16_t)(vy + 4 - s_vs.scroll_y), con, vos_rgb(64, 255, 64));
    }

    /* 2. Widgets in z-order */
    int count = vscript_widget_count(s_vs.vm);
    uint32_t now = hal_millis();
    for (int i = 0; i < count; i++) {
        const vscript_widget_t *w = vscript_widget_get(s_vs.vm, i);
        if (!w || !w->active || !w->visible) continue;

        int16_t wx = (int16_t)(vx + 1 + w->x - s_vs.scroll_x);
        int16_t wy = (int16_t)(vy + 1 + w->y - s_vs.scroll_y);

        switch (w->kind) {
            case VS_WIDGET_LABEL: {
                if (w->bg >= 0 && w->w > 0 && w->h > 0) {
                    gfx_fill_rect(wx, wy, (int16_t)w->w, (int16_t)w->h, vscript_rgb888_to_565((uint32_t)w->bg));
                }
                vos_color_t fg = (w->color == 0 && w->bg < 0) ? th->text : vscript_rgb888_to_565((uint32_t)w->color);
                gfx_text(wx, wy, w->text, fg);
                break;
            }
            case VS_WIDGET_BUTTON: {
                bool pressed = ((int32_t)(w->press_until_ms - now) > 0);
                vos_color_t bg = (w->bg >= 0) ? vscript_rgb888_to_565((uint32_t)w->bg) : th->panel_bg;
                vos_color_t fg = (w->color == 0 && w->bg < 0) ? th->text : vscript_rgb888_to_565((uint32_t)w->color);
                if (pressed) gfx_panel_sunken(wx, wy, (int16_t)w->w, (int16_t)w->h, th, bg);
                else         gfx_panel_raised(wx, wy, (int16_t)w->w, (int16_t)w->h, th, bg);
                if (i == s_vs.focused_btn) {
                    gfx_draw_rect((int16_t)(wx + 2), (int16_t)(wy + 2), (int16_t)(w->w - 4), (int16_t)(w->h - 4), th->accent);
                }
                gfx_text_centered(wx, wy, (int16_t)w->w, (int16_t)w->h, w->text, fg);
                break;
            }
            case VS_WIDGET_BOX: {
                vos_color_t bg = vscript_rgb888_to_565((uint32_t)(w->bg >= 0 ? w->bg : 0x3060C0));
                gfx_fill_rect(wx, wy, (int16_t)w->w, (int16_t)w->h, bg);
                break;
            }
            case VS_WIDGET_CANVAS: {
                if (w->pixels) {
                    for (int py = 0; py < w->h; py++) {
                        int16_t sy = (int16_t)(wy + py);
                        if (sy < vy + 1 || sy >= vy + vh - 1) continue;
                        const uint16_t *row = w->pixels + py * w->w;
                        for (int px = 0; px < w->w; px++) {
                            gfx_pixel((int16_t)(wx + px), sy, row[px]);
                        }
                    }
                }
                gfx_draw_rect(wx, wy, (int16_t)w->w, (int16_t)w->h, th->border_dark);
                break;
            }
        }
    }
}

static void vs_modal_open_cb(const char *path, void *ctx) {
    (void)ctx;
    app_vscript_open_file(path, false);
}

static void vs_modal_save_cb(const char *path, void *ctx) {
    (void)ctx;
    if (!path || !path[0]) return;
    snprintf(s_vs.path, sizeof(s_vs.path), "%s", path);
    vs_save_file();
}

static void draw_vscript_editor(int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    /* Editor toolbar */
    gfx_button((int16_t)(cx + 3),   (int16_t)(cy + 2), 34, 15, "Run",  th, false, true);
    gfx_button((int16_t)(cx + 39),  (int16_t)(cy + 2), 38, 15, "Open", th, false, false);
    gfx_button((int16_t)(cx + 79),  (int16_t)(cy + 2), 38, 15, "Save", th, false, false);
    gfx_button((int16_t)(cx + 119), (int16_t)(cy + 2), 38, 15, "Demo", th, false, false);
    gfx_button((int16_t)(cx + 159), (int16_t)(cy + 2), 30, 15, "Clr",  th, false, false);

    /* Code box */
    int16_t ex = (int16_t)(cx + 3);
    int16_t ey = (int16_t)(cy + 20);
    int16_t ew = (int16_t)(cw - 6);
    int16_t eh = (int16_t)(ch - 34);
    gfx_panel_sunken(ex, ey, ew, eh, th, th->field_bg);

    int max_cols = (ew - 28) / 8;
    if (max_cols < 1) max_cols = 1;
    int line_no = 1;
    int col = 0;
    int16_t ty = (int16_t)(ey + 4);
    int16_t tx = (int16_t)(ex + 24);
    bool in_comment = false;

    char lnbuf[16];
    snprintf(lnbuf, sizeof(lnbuf), "%2d", line_no);
    gfx_text((int16_t)(ex + 3), ty, lnbuf, th->text_dim);

    for (size_t i = 0; i < s_vs.src_len; i++) {
        char c = s_vs.src[i];
        if (c == '\r') continue;
        if (c == '\n') {
            line_no++;
            col = 0;
            in_comment = false;
            tx = (int16_t)(ex + 24);
            ty = (int16_t)(ty + 10);
            if (ty + 8 <= ey + eh - 2) {
                snprintf(lnbuf, sizeof(lnbuf), "%2d", line_no);
                gfx_text((int16_t)(ex + 3), ty, lnbuf, th->text_dim);
            }
            continue;
        }
        if (c == '#') in_comment = true;
        if (col < max_cols && ty + 8 <= ey + eh - 2) {
            gfx_char(tx, ty, c, in_comment ? th->text_dim : th->field_text);
        }
        tx = (int16_t)(tx + 8);
        col++;
    }

    if (((hal_millis() / 450u) & 1u) == 0 && ty + 8 <= ey + eh - 2 && col < max_cols) {
        gfx_fill_rect(tx, ty, 2, 8, th->accent);
    }

    /* Footer status / error line */
    vos_color_t scol = (strncmp(s_vs.status, "L", 1) == 0 || strncmp(s_vs.status, "ERR", 3) == 0) ? th->danger : th->text_dim;
    gfx_text((int16_t)(cx + 4), (int16_t)(cy + ch - 11), s_vs.status, scol);
}

static void vs_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win;
    if (s_vs.running_view) {
        draw_vscript_runner(cx, cy, cw, ch, th);
    } else {
        draw_vscript_editor(cx, cy, cw, ch, th);
    }
}

static void vs_cycle_focus_button(void) {
    if (!s_vs.vm) return;
    int count = vscript_widget_count(s_vs.vm);
    for (int step = 1; step <= count; step++) {
        int idx = (s_vs.focused_btn + step) % count;
        const vscript_widget_t *w = vscript_widget_get(s_vs.vm, idx);
        if (w && w->active && w->visible && w->kind == VS_WIDGET_BUTTON) {
            s_vs.focused_btn = idx;
            return;
        }
    }
}

static void vs_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win;
    if (s_vs.running_view) {
        int16_t vx = (int16_t)(cx + 3);
        int16_t vy = (int16_t)(cy + 21);
        int16_t vw = (int16_t)(cw - 6);
        int16_t vh = (int16_t)(ch - 24);

        if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
            vos_rect_t r_edit = { (int16_t)(cx + 3), (int16_t)(cy + 2), 38, 15 };
            vos_rect_t r_stop = { (int16_t)(cx + 44), (int16_t)(cy + 2), 38, 15 };
            if (vos_rect_contains(r_edit, evt->x, evt->y)) {
                if (s_vs.vm) vscript_stop(s_vs.vm);
                s_vs.running_view = false;
                hal_beep(660, 15);
                return;
            }
            if (vos_rect_contains(r_stop, evt->x, evt->y)) {
                if (s_vs.vm) vscript_stop(s_vs.vm);
                hal_beep(440, 25);
                return;
            }
            vos_rect_t vr = { vx, vy, vw, vh };
            if (s_vs.vm && vos_rect_contains(vr, evt->x, evt->y)) {
                vscript_push_mouse(s_vs.vm, VS_MOUSE_DOWN,
                                   (evt->x - vx) + s_vs.scroll_x,
                                   (evt->y - vy) + s_vs.scroll_y, true);
            }
        } else if (evt->type == VOS_EVT_MOUSE_UP && evt->button == 1) {
            if (s_vs.vm) {
                vscript_push_mouse(s_vs.vm, VS_MOUSE_UP,
                                   (evt->x - vx) + s_vs.scroll_x,
                                   (evt->y - vy) + s_vs.scroll_y, false);
            }
        } else if (evt->type == VOS_EVT_MOUSE_MOVE) {
            vos_rect_t vr = { vx, vy, vw, vh };
            if (s_vs.vm && vos_rect_contains(vr, evt->x, evt->y)) {
                vscript_push_mouse(s_vs.vm, VS_MOUSE_MOVE,
                                   (evt->x - vx) + s_vs.scroll_x,
                                   (evt->y - vy) + s_vs.scroll_y,
                                   evt->button == 1);
            }
        } else if (evt->type == VOS_EVT_MOUSE_WHEEL) {
            int rw = 0, rh = 0;
            vscript_window_size(s_vs.vm, &rw, &rh, NULL);
            s_vs.scroll_y += (evt->wheel > 0) ? -16 : 16;
            if (s_vs.scroll_y < 0) s_vs.scroll_y = 0;
            if (rh > vh && s_vs.scroll_y > rh - vh) s_vs.scroll_y = rh - vh;
        } else if (evt->type == VOS_EVT_KEY_DOWN) {
            /* Ctrl+C stops runaway scripts cleanly */
            if ((evt->mods & 0x02u) && (evt->key == 'c' || evt->key == 'C')) {
                if (s_vs.vm) vscript_stop(s_vs.vm);
                hal_beep(440, 30);
                return;
            }
            /* Shift+Arrows pans oversized scripts (>320x320) */
            if (evt->mods & 0x01u) {
                int rw = 0, rh = 0;
                vscript_window_size(s_vs.vm, &rw, &rh, NULL);
                if (evt->key == VOS_KEY_RIGHT) s_vs.scroll_x += 16;
                if (evt->key == VOS_KEY_LEFT)  s_vs.scroll_x -= 16;
                if (evt->key == VOS_KEY_DOWN)  s_vs.scroll_y += 16;
                if (evt->key == VOS_KEY_UP)    s_vs.scroll_y -= 16;
                if (s_vs.scroll_x < 0) s_vs.scroll_x = 0;
                if (s_vs.scroll_y < 0) s_vs.scroll_y = 0;
                if (rw > vw && s_vs.scroll_x > rw - vw) s_vs.scroll_x = rw - vw;
                if (rh > vh && s_vs.scroll_y > rh - vh) s_vs.scroll_y = rh - vh;
                return;
            }
            /* Key-mode button focus traversal & activation */
            if (evt->key == VOS_KEY_TAB) {
                vs_cycle_focus_button();
            } else if (evt->key == VOS_KEY_ENTER && s_vs.focused_btn >= 0 && s_vs.vm) {
                (void)vscript_click_widget(s_vs.vm, s_vs.focused_btn);
            }
        }
        return;
    }

    /* Editor View Events */
    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        vos_rect_t r_run  = { (int16_t)(cx + 3),   (int16_t)(cy + 2), 34, 15 };
        vos_rect_t r_open = { (int16_t)(cx + 39),  (int16_t)(cy + 2), 38, 15 };
        vos_rect_t r_save = { (int16_t)(cx + 79),  (int16_t)(cy + 2), 38, 15 };
        vos_rect_t r_demo = { (int16_t)(cx + 119), (int16_t)(cy + 2), 38, 15 };
        vos_rect_t r_clr  = { (int16_t)(cx + 159), (int16_t)(cy + 2), 30, 15 };
        if (vos_rect_contains(r_run, evt->x, evt->y))  { vs_start_script(); return; }
        if (vos_rect_contains(r_open, evt->x, evt->y)) { modal_open_file("Open Script", "/Apps", ".vs", vs_modal_open_cb, NULL); return; }
        if (vos_rect_contains(r_save, evt->x, evt->y)) {
            const char *base = strrchr(s_vs.path, '/');
            modal_save_file("Save Script", "/Apps", base ? base + 1 : "script.vs", vs_modal_save_cb, NULL);
            return;
        }
        if (vos_rect_contains(r_demo, evt->x, evt->y)) { vs_load_demo(s_vs.demo_idx + 1); hal_beep(880, 15); return; }
        if (vos_rect_contains(r_clr, evt->x, evt->y))  { s_vs.src[0] = '\0'; s_vs.src_len = 0; s_vs.status[0] = '\0'; return; }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if ((evt->mods & 0x02u) && (evt->key == 'o' || evt->key == 'O')) {
            modal_open_file("Open Script", "/Apps", ".vs", vs_modal_open_cb, NULL);
            return;
        }
        if ((evt->mods & 0x02u) && (evt->key == 'r' || evt->key == 'R')) { vs_start_script(); return; }
        if ((evt->mods & 0x02u) && (evt->key == 's' || evt->key == 'S')) {
            if (evt->mods & 0x01u) {
                const char *base = strrchr(s_vs.path, '/');
                modal_save_file("Save Script", "/Apps", base ? base + 1 : "script.vs", vs_modal_save_cb, NULL);
            } else {
                vs_save_file();
            }
            return;
        }
        if (evt->key == VOS_KEY_BACKSPACE) {
            if (s_vs.src_len > 0) s_vs.src[--s_vs.src_len] = '\0';
        } else if (evt->key == VOS_KEY_ENTER) {
            if (s_vs.src_len + 1 < VS_SRC_MAX) {
                s_vs.src[s_vs.src_len++] = '\n';
                s_vs.src[s_vs.src_len] = '\0';
            }
        } else if (evt->key == VOS_KEY_TAB) {
            if (s_vs.src_len + 2 < VS_SRC_MAX) {
                s_vs.src[s_vs.src_len++] = ' ';
                s_vs.src[s_vs.src_len++] = ' ';
                s_vs.src[s_vs.src_len] = '\0';
            }
        } else if (evt->key >= 32 && evt->key <= 126) {
            if (s_vs.src_len + 1 < VS_SRC_MAX) {
                s_vs.src[s_vs.src_len++] = (char)evt->key;
                s_vs.src[s_vs.src_len] = '\0';
            }
        }
    }
}

static const vos_app_desc_t s_vscript_app = {
    .id                = "vscript",
    .name              = "VScript",
    .short_label       = "VScript",
    .category          = VOS_CAT_UTILITIES,
    .default_w         = 256,
    .default_h         = 214,
    .on_open           = vs_open,
    .on_close          = vs_close,
    .on_draw           = vs_draw,
    .on_event          = vs_event,
    .continuous_redraw = true
};

const vos_app_desc_t *app_vscript_desc(void) {
    return &s_vscript_app;
}
