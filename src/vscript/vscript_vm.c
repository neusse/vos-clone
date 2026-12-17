#include "vscript/vscript_internal.h"
#include "gui/font8x8.h"

#include <ctype.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * RGB888 <-> RGB565 exact quantization (matches Volos q565)
 * -------------------------------------------------------------------------- */
uint16_t vscript_rgb888_to_565(uint32_t rgb) {
    uint8_t r = (uint8_t)((rgb >> 16) & 0xFFu);
    uint8_t g = (uint8_t)((rgb >> 8) & 0xFFu);
    uint8_t b = (uint8_t)(rgb & 0xFFu);
    return (uint16_t)(((r & 0xF8u) << 8) | ((g & 0xFCu) << 3) | (b >> 3));
}

uint32_t vscript_rgb565_to_888(uint16_t c565) {
    uint32_t r5 = (c565 >> 11) & 0x1Fu;
    uint32_t g6 = (c565 >> 5) & 0x3Fu;
    uint32_t b5 = c565 & 0x1Fu;
    uint32_t r = (r5 << 3) | (r5 >> 2);
    uint32_t g = (g6 << 2) | (g6 >> 4);
    uint32_t b = (b5 << 3) | (b5 >> 2);
    return (r << 16) | (g << 8) | b;
}

double vs_round_away(double x) {
    return (x >= 0.0) ? floor(x + 0.5) : ceil(x - 0.5);
}

/* --------------------------------------------------------------------------
 * Arena allocator & error reporting
 * -------------------------------------------------------------------------- */
void *vs_arena_alloc(vscript_vm_t *vm, size_t bytes) {
    size_t aligned = (bytes + 7u) & ~7u;
    if (vm->arena_used + aligned > vm->arena_size) {
        vs_set_error(vm, 0, "out of VScript arena memory");
        return NULL;
    }
    void *ptr = vm->arena + vm->arena_used;
    vm->arena_used += aligned;
    return ptr;
}

const char *vs_arena_strdup(vscript_vm_t *vm, const char *s, size_t len) {
    char *dst = (char *)vs_arena_alloc(vm, len + 1);
    if (!dst) return NULL;
    if (len > 0) memcpy(dst, s, len);
    dst[len] = '\0';
    return dst;
}

void vs_set_error(vscript_vm_t *vm, int line, const char *fmt, ...) {
    if (!vm || vm->status == VS_STATUS_ERROR) return;
    vm->status = VS_STATUS_ERROR;
    vm->error_line = line;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(vm->error_msg, sizeof(vm->error_msg), fmt, ap);
    va_end(ap);
}

/* --------------------------------------------------------------------------
 * Value helpers
 * -------------------------------------------------------------------------- */
bool vs_is_truthy(vs_val_t v) {
    if (v.kind == VS_VAL_NUM) return v.as.num != 0.0;
    if (v.kind == VS_VAL_STR) return v.as.str && v.as.str[0] != '\0';
    return true; /* Widget handles are truthy */
}

const char *vs_val_to_str(vscript_vm_t *vm, vs_val_t v) {
    if (v.kind == VS_VAL_STR) {
        return v.as.str ? v.as.str : "";
    }
    if (v.kind == VS_VAL_WIDGET) {
        int id = v.as.widget_id;
        if (id >= 0 && id < vm->widget_count) {
            switch (vm->widgets[id].kind) {
                case VS_WIDGET_LABEL:  return "[label]";
                case VS_WIDGET_BUTTON: return "[button]";
                case VS_WIDGET_BOX:    return "[box]";
                case VS_WIDGET_CANVAS: return "[canvas]";
            }
        }
        return "[widget]";
    }
    double x = v.as.num;
    if (x == 0.0) x = 0.0; /* Normalize -0 */
    char buf[48];
    if (fabs(x) < 1e15 && floor(x) == x) {
        snprintf(buf, sizeof(buf), "%.0f", x);
    } else {
        snprintf(buf, sizeof(buf), "%.10g", x);
    }
    return vs_arena_strdup(vm, buf, strlen(buf));
}

static uint32_t vm_now_ms(const vscript_vm_t *vm) {
    return vm->time_ms_fn ? vm->time_ms_fn() : 0u;
}

static uint32_t vm_rand_u32(vscript_vm_t *vm) {
    vm->rng_state = vm->rng_state * 1664525u + 1013904223u;
    return vm->rng_state;
}

static void vm_console_append(vscript_vm_t *vm, const char *line) {
    vm->console_active = true;
    size_t add = strlen(line);
    if (add > 510) add = 510;
    if (vm->console_len + add + 2 >= VS_CON_MAX) {
        /* Discard older half at next newline */
        size_t cut = vm->console_len / 2;
        while (cut < vm->console_len && vm->console[cut] != '\n') cut++;
        if (cut < vm->console_len) cut++;
        size_t keep = vm->console_len - cut;
        memmove(vm->console, vm->console + cut, keep);
        vm->console_len = keep;
    }
    memcpy(vm->console + vm->console_len, line, add);
    vm->console_len += add;
    vm->console[vm->console_len++] = '\n';
    vm->console[vm->console_len] = '\0';
}

/* --------------------------------------------------------------------------
 * Canvas drawing primitives (exact RGB565 semantics from docs.html/simulator.html)
 * -------------------------------------------------------------------------- */
static inline void cv_put_px(vscript_widget_t *w, int x, int y, uint16_t c565) {
    if (!w->pixels || x < 0 || x >= w->w || y < 0 || y >= w->h) return;
    w->pixels[y * w->w + x] = c565;
}

static void cv_fill_rect(vscript_widget_t *w, int x, int y, int rw, int rh, uint16_t c565) {
    if (rw == 0 || rh == 0) return;
    if (rw < 0) { x += rw; rw = -rw; }
    if (rh < 0) { y += rh; rh = -rh; }
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = (x + rw) > w->w ? w->w : (x + rw);
    int y1 = (y + rh) > w->h ? w->h : (y + rh);
    for (int py = y0; py < y1; py++) {
        uint16_t *row = w->pixels + py * w->w;
        for (int px = x0; px < x1; px++) {
            row[px] = c565;
        }
    }
}

static void cv_draw_rect(vscript_widget_t *w, int x, int y, int rw, int rh, uint16_t c565) {
    if (rw == 0 || rh == 0) return;
    if (rw < 0) { x += rw; rw = -rw; }
    if (rh < 0) { y += rh; rh = -rh; }
    for (int px = x; px < x + rw; px++) {
        cv_put_px(w, px, y, c565);
        cv_put_px(w, px, y + rh - 1, c565);
    }
    for (int py = y; py < y + rh; py++) {
        cv_put_px(w, x, py, c565);
        cv_put_px(w, x + rw - 1, py, c565);
    }
}

static void cv_draw_line(vscript_widget_t *w, int x0, int y0, int x1, int y1, uint16_t c565, int width) {
    if (width < 1) width = 1;
    int half = width / 2;
    int dx = abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    int steps = 0;

    for (;;) {
        if (width == 1) {
            cv_put_px(w, x0, y0, c565);
        } else {
            cv_fill_rect(w, x0 - half, y0 - half, width, width, c565);
        }
        if ((x0 == x1 && y0 == y1) || ++steps >= 5000) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void cv_draw_circle(vscript_widget_t *w, int cx, int cy, int r, uint16_t c565, bool filled) {
    if (r < 0) return;
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        if (filled) {
            cv_fill_rect(w, cx - x, cy + y, 2 * x + 1, 1, c565);
            cv_fill_rect(w, cx - x, cy - y, 2 * x + 1, 1, c565);
            cv_fill_rect(w, cx - y, cy + x, 2 * y + 1, 1, c565);
            cv_fill_rect(w, cx - y, cy - x, 2 * y + 1, 1, c565);
        } else {
            cv_put_px(w, cx + x, cy + y, c565);
            cv_put_px(w, cx + y, cy + x, c565);
            cv_put_px(w, cx - y, cy + x, c565);
            cv_put_px(w, cx - x, cy + y, c565);
            cv_put_px(w, cx - x, cy - y, c565);
            cv_put_px(w, cx - y, cy - x, c565);
            cv_put_px(w, cx + y, cy - x, c565);
            cv_put_px(w, cx + x, cy - y, c565);
        }
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x + 1);
        }
    }
}

static void cv_draw_text(vscript_widget_t *w, int x, int y, const char *txt, uint16_t c565, int size_px) {
    /* Snap size to nearest of {14, 18, 20, 24, 28, 32, 48}, render with scaled 8x8 bitmap font */
    int scale = 1;
    if (size_px >= 40) scale = 4;
    else if (size_px >= 28) scale = 3;
    else if (size_px >= 18) scale = 2;

    int adv = 8 * scale;
    int line_h = (int)vs_round_away((double)(adv) * 1.12);
    int cx = x, cy = y;
    for (const char *p = txt; *p; p++) {
        if (*p == '\n') {
            cx = x;
            cy += line_h;
            continue;
        }
        char ch = (*p >= 32 && *p <= 126) ? *p : '?';
        const uint8_t *glyph = VOS_FONT8X8[(uint8_t)(ch - 32)];
        for (int row = 0; row < 8; row++) {
            uint8_t bits = glyph[row];
            if (!bits) continue;
            for (int col = 0; col < 8; col++) {
                if (bits & (1u << col)) {
                    if (scale == 1) {
                        cv_put_px(w, cx + col, cy + row, c565);
                    } else {
                        cv_fill_rect(w, cx + col * scale, cy + row * scale, scale, scale, c565);
                    }
                }
            }
        }
        cx += adv;
    }
}

/* --------------------------------------------------------------------------
 * Built-in execution (35 functions)
 * -------------------------------------------------------------------------- */
static bool expect_num(vscript_vm_t *vm, vs_val_t v, double *out, int line) {
    if (v.kind != VS_VAL_NUM) {
        vs_set_error(vm, line, "expected a number");
        return false;
    }
    *out = v.as.num;
    return true;
}

static vscript_widget_t *expect_canvas(vscript_vm_t *vm, vs_val_t v, int line) {
    if (v.kind != VS_VAL_WIDGET || v.as.widget_id < 0 || v.as.widget_id >= vm->widget_count ||
        vm->widgets[v.as.widget_id].kind != VS_WIDGET_CANVAS) {
        vs_set_error(vm, line, "first argument must be a canvas");
        return NULL;
    }
    return &vm->widgets[v.as.widget_id];
}

static bool exec_builtin(vscript_vm_t *vm, vs_builtin_id_t bi, vs_val_t *args, int argc, vs_val_t *res, int line) {
    *res = (vs_val_t){ VS_VAL_NUM, { .num = 0.0 } };
    double a = 0, b = 0, c = 0, d = 0;

    switch (bi) {
        case BI_INT:
            if (!expect_num(vm, args[0], &a, line)) return false;
            res->as.num = trunc(a);
            return true;
        case BI_ROUND:
            if (!expect_num(vm, args[0], &a, line)) return false;
            res->as.num = vs_round_away(a);
            return true;
        case BI_FLOOR:
            if (!expect_num(vm, args[0], &a, line)) return false;
            res->as.num = floor(a);
            return true;
        case BI_ABS:
            if (!expect_num(vm, args[0], &a, line)) return false;
            res->as.num = fabs(a);
            return true;
        case BI_SQRT:
            if (!expect_num(vm, args[0], &a, line)) return false;
            if (a < 0.0) { vs_set_error(vm, line, "sqrt of a number below 0"); return false; }
            res->as.num = sqrt(a);
            return true;
        case BI_POW:
            if (!expect_num(vm, args[0], &a, line) || !expect_num(vm, args[1], &b, line)) return false;
            res->as.num = pow(a, b);
            return true;
        case BI_SIN:
            if (!expect_num(vm, args[0], &a, line)) return false;
            res->as.num = sin(a);
            return true;
        case BI_COS:
            if (!expect_num(vm, args[0], &a, line)) return false;
            res->as.num = cos(a);
            return true;
        case BI_MIN:
            if (!expect_num(vm, args[0], &a, line) || !expect_num(vm, args[1], &b, line)) return false;
            res->as.num = (a < b) ? a : b;
            return true;
        case BI_MAX:
            if (!expect_num(vm, args[0], &a, line) || !expect_num(vm, args[1], &b, line)) return false;
            res->as.num = (a > b) ? a : b;
            return true;
        case BI_RND: {
            if (!expect_num(vm, args[0], &a, line) || !expect_num(vm, args[1], &b, line)) return false;
            long lo = (long)ceil(a);
            long hi = (long)floor(b);
            if (hi < lo) { long tmp = lo; lo = hi; hi = tmp; }
            unsigned long span = (unsigned long)(hi - lo) + 1ul;
            res->as.num = (double)(lo + (long)(vm_rand_u32(vm) % span));
            return true;
        }
        case BI_RANDOM:
            res->as.num = (double)vm_rand_u32(vm) / 4294967296.0;
            return true;

        /* Text & Conversion */
        case BI_STR:
            res->kind = VS_VAL_STR;
            res->as.str = vs_val_to_str(vm, args[0]);
            return res->as.str != NULL;
        case BI_NUM: {
            if (args[0].kind == VS_VAL_NUM) {
                res->as.num = args[0].as.num;
                return true;
            }
            if (args[0].kind != VS_VAL_STR) {
                vs_set_error(vm, line, "cannot convert to number");
                return false;
            }
            const char *s = args[0].as.str;
            while (*s && isspace((unsigned char)*s)) s++;
            if (*s == '\0') { vs_set_error(vm, line, "not a valid number"); return false; }
            char *endp = NULL;
            double v = 0.0;
            if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
                v = (double)strtoull(s + 2, &endp, 16);
            } else {
                v = strtod(s, &endp);
            }
            while (endp && *endp && isspace((unsigned char)*endp)) endp++;
            if (!endp || *endp != '\0') {
                vs_set_error(vm, line, "not a valid number");
                return false;
            }
            res->as.num = v;
            return true;
        }
        case BI_LEN: {
            const char *s = vs_val_to_str(vm, args[0]);
            res->as.num = (double)strlen(s);
            return true;
        }
        case BI_UPPER:
        case BI_LOWER: {
            if (args[0].kind != VS_VAL_STR) { vs_set_error(vm, line, "expected text"); return false; }
            size_t n = strlen(args[0].as.str);
            char *dst = (char *)vs_arena_alloc(vm, n + 1);
            if (!dst) return false;
            for (size_t i = 0; i < n; i++) {
                unsigned char ch = (unsigned char)args[0].as.str[i];
                dst[i] = (char)((bi == BI_UPPER) ? toupper(ch) : tolower(ch));
            }
            dst[n] = '\0';
            res->kind = VS_VAL_STR;
            res->as.str = dst;
            return true;
        }
        case BI_MID: {
            if (args[0].kind != VS_VAL_STR) { vs_set_error(vm, line, "expected text"); return false; }
            if (!expect_num(vm, args[1], &a, line)) return false;
            int slen = (int)strlen(args[0].as.str);
            int from = (int)trunc(a); /* 1-based */
            int count = slen;
            if (argc == 3) {
                if (!expect_num(vm, args[2], &b, line)) return false;
                count = (int)trunc(b);
            }
            if (from < 1) {
                count -= (1 - from);
                from = 1;
            }
            int start = from - 1;
            if (count <= 0 || start >= slen) {
                res->kind = VS_VAL_STR;
                res->as.str = "";
                return true;
            }
            if (start + count > slen) count = slen - start;
            res->kind = VS_VAL_STR;
            res->as.str = vs_arena_strdup(vm, args[0].as.str + start, (size_t)count);
            return res->as.str != NULL;
        }
        case BI_FIND: {
            if (args[0].kind != VS_VAL_STR) { vs_set_error(vm, line, "expected text"); return false; }
            const char *part = vs_val_to_str(vm, args[1]);
            const char *hit = strstr(args[0].as.str, part);
            res->as.num = hit ? (double)((hit - args[0].as.str) + 1) : 0.0;
            return true;
        }
        case BI_CHR: {
            if (!expect_num(vm, args[0], &a, line)) return false;
            char ch = (char)((int)trunc(a) & 0xFF);
            res->kind = VS_VAL_STR;
            res->as.str = vs_arena_strdup(vm, &ch, 1);
            return res->as.str != NULL;
        }
        case BI_ASC: {
            if (args[0].kind != VS_VAL_STR) { vs_set_error(vm, line, "expected text"); return false; }
            res->as.num = (double)(unsigned char)args[0].as.str[0];
            return true;
        }

        /* System, Color & Mouse */
        case BI_TIME:
            res->as.num = (double)(vm_now_ms(vm) - vm->start_ms);
            return true;
        case BI_RGB: {
            if (!expect_num(vm, args[0], &a, line) ||
                !expect_num(vm, args[1], &b, line) ||
                !expect_num(vm, args[2], &c, line)) return false;
            int r = (int)trunc(a); if (r < 0) r = 0; if (r > 255) r = 255;
            int g = (int)trunc(b); if (g < 0) g = 0; if (g > 255) g = 255;
            int bl = (int)trunc(c); if (bl < 0) bl = 0; if (bl > 255) bl = 255;
            res->as.num = (double)(((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl);
            return true;
        }
        case BI_MOUSEX: {
            int x = vm->mouse_x;
            if (argc == 1) {
                if (args[0].kind != VS_VAL_WIDGET || args[0].as.widget_id < 0 || args[0].as.widget_id >= vm->widget_count) {
                    vs_set_error(vm, line, "expected widget"); return false;
                }
                x -= vm->widgets[args[0].as.widget_id].x;
            }
            res->as.num = (double)x;
            return true;
        }
        case BI_MOUSEY: {
            int y = vm->mouse_y;
            if (argc == 1) {
                if (args[0].kind != VS_VAL_WIDGET || args[0].as.widget_id < 0 || args[0].as.widget_id >= vm->widget_count) {
                    vs_set_error(vm, line, "expected widget"); return false;
                }
                y -= vm->widgets[args[0].as.widget_id].y;
            }
            res->as.num = (double)y;
            return true;
        }
        case BI_MOUSEDOWN:
            res->as.num = vm->mouse_down ? 1.0 : 0.0;
            return true;

        /* Canvas Drawing (9) */
        case BI_CLS: {
            vscript_widget_t *w = expect_canvas(vm, args[0], line);
            if (!w) return false;
            uint32_t rgb = (uint32_t)(w->bg & 0xFFFFFF);
            if (argc >= 2) {
                if (!expect_num(vm, args[1], &a, line)) return false;
                rgb = (uint32_t)((int64_t)trunc(a) & 0xFFFFFF);
            }
            uint16_t c565 = vscript_rgb888_to_565(rgb);
            cv_fill_rect(w, 0, 0, w->w, w->h, c565);
            return true;
        }
        case BI_PIXEL: {
            vscript_widget_t *w = expect_canvas(vm, args[0], line);
            if (!w || !expect_num(vm, args[1], &a, line) || !expect_num(vm, args[2], &b, line)) return false;
            uint32_t rgb = (uint32_t)(w->color & 0xFFFFFF);
            if (argc >= 4) {
                if (!expect_num(vm, args[3], &c, line)) return false;
                rgb = (uint32_t)((int64_t)trunc(c) & 0xFFFFFF);
            }
            cv_put_px(w, (int)vs_round_away(a), (int)vs_round_away(b), vscript_rgb888_to_565(rgb));
            return true;
        }
        case BI_LINE: {
            vscript_widget_t *w = expect_canvas(vm, args[0], line);
            if (!w || !expect_num(vm, args[1], &a, line) || !expect_num(vm, args[2], &b, line) ||
                !expect_num(vm, args[3], &c, line) || !expect_num(vm, args[4], &d, line)) return false;
            uint32_t rgb = (uint32_t)(w->color & 0xFFFFFF);
            int width = 1;
            if (argc >= 6) {
                double col;
                if (!expect_num(vm, args[5], &col, line)) return false;
                rgb = (uint32_t)((int64_t)trunc(col) & 0xFFFFFF);
            }
            if (argc >= 7) {
                double wd;
                if (!expect_num(vm, args[6], &wd, line)) return false;
                width = (int)trunc(wd);
            }
            cv_draw_line(w, (int)vs_round_away(a), (int)vs_round_away(b),
                         (int)vs_round_away(c), (int)vs_round_away(d),
                         vscript_rgb888_to_565(rgb), width);
            return true;
        }
        case BI_RECT:
        case BI_FILLRECT: {
            vscript_widget_t *w = expect_canvas(vm, args[0], line);
            if (!w || !expect_num(vm, args[1], &a, line) || !expect_num(vm, args[2], &b, line) ||
                !expect_num(vm, args[3], &c, line) || !expect_num(vm, args[4], &d, line)) return false;
            uint32_t rgb = (uint32_t)(w->color & 0xFFFFFF);
            if (argc >= 6) {
                double col;
                if (!expect_num(vm, args[5], &col, line)) return false;
                rgb = (uint32_t)((int64_t)trunc(col) & 0xFFFFFF);
            }
            uint16_t c565 = vscript_rgb888_to_565(rgb);
            if (bi == BI_RECT) cv_draw_rect(w, (int)vs_round_away(a), (int)vs_round_away(b), (int)vs_round_away(c), (int)vs_round_away(d), c565);
            else cv_fill_rect(w, (int)vs_round_away(a), (int)vs_round_away(b), (int)vs_round_away(c), (int)vs_round_away(d), c565);
            return true;
        }
        case BI_CIRCLE:
        case BI_FILLCIRCLE: {
            vscript_widget_t *w = expect_canvas(vm, args[0], line);
            if (!w || !expect_num(vm, args[1], &a, line) || !expect_num(vm, args[2], &b, line) ||
                !expect_num(vm, args[3], &c, line)) return false;
            uint32_t rgb = (uint32_t)(w->color & 0xFFFFFF);
            if (argc >= 5) {
                if (!expect_num(vm, args[4], &d, line)) return false;
                rgb = (uint32_t)((int64_t)trunc(d) & 0xFFFFFF);
            }
            cv_draw_circle(w, (int)vs_round_away(a), (int)vs_round_away(b), (int)vs_round_away(c),
                           vscript_rgb888_to_565(rgb), bi == BI_FILLCIRCLE);
            return true;
        }
        case BI_DRAWTEXT: {
            vscript_widget_t *w = expect_canvas(vm, args[0], line);
            if (!w || !expect_num(vm, args[1], &a, line) || !expect_num(vm, args[2], &b, line)) return false;
            const char *txt = vs_val_to_str(vm, args[3]);
            uint32_t rgb = (uint32_t)(w->color & 0xFFFFFF);
            int sz = 20;
            if (argc >= 5) {
                if (!expect_num(vm, args[4], &c, line)) return false;
                rgb = (uint32_t)((int64_t)trunc(c) & 0xFFFFFF);
            }
            if (argc >= 6) {
                if (!expect_num(vm, args[5], &d, line)) return false;
                sz = (int)vs_round_away(d);
            }
            cv_draw_text(w, (int)vs_round_away(a), (int)vs_round_away(b), txt, vscript_rgb888_to_565(rgb), sz);
            return true;
        }
        case BI_GETPIXEL: {
            vscript_widget_t *w = expect_canvas(vm, args[0], line);
            if (!w || !expect_num(vm, args[1], &a, line) || !expect_num(vm, args[2], &b, line)) return false;
            int px = (int)vs_round_away(a);
            int py = (int)vs_round_away(b);
            if (!w->pixels || px < 0 || px >= w->w || py < 0 || py >= w->h) {
                res->as.num = -1.0;
            } else {
                res->as.num = (double)vscript_rgb565_to_888(w->pixels[py * w->w + px]);
            }
            return true;
        }
        default:
            vs_set_error(vm, line, "unknown built-in function");
            return false;
    }
}

/* --------------------------------------------------------------------------
 * Event Queue
 * -------------------------------------------------------------------------- */
static void evq_push(vscript_vm_t *vm, vs_queued_ev_t ev) {
    if (ev.kind == VS_EV_MMOVE) {
        if (vm->move_queued) {
            /* Update the latest queued move in-place */
            for (int i = 0; i < vm->evq_count; i++) {
                int idx = (vm->evq_head + i) % VS_EVQ_CAP;
                if (vm->evq[idx].kind == VS_EV_MMOVE) {
                    vm->evq[idx].x = ev.x;
                    vm->evq[idx].y = ev.y;
                    return;
                }
            }
        }
        vm->move_queued = true;
    }
    if (vm->evq_count >= VS_EVQ_CAP) return;
    vm->evq[vm->evq_tail] = ev;
    vm->evq_tail = (vm->evq_tail + 1) % VS_EVQ_CAP;
    vm->evq_count++;
}

static bool evq_pop(vscript_vm_t *vm, vs_queued_ev_t *out) {
    if (vm->evq_count == 0) return false;
    *out = vm->evq[vm->evq_head];
    vm->evq_head = (vm->evq_head + 1) % VS_EVQ_CAP;
    vm->evq_count--;
    if (out->kind == VS_EV_MMOVE) vm->move_queued = false;
    return true;
}

static bool has_mouse_handler(const vscript_vm_t *vm, vs_ev_kind_t k) {
    for (int i = 0; i < vm->handler_count; i++) {
        if (vm->handlers[i].kind == k) return true;
    }
    return false;
}

static int widget_at(const vscript_vm_t *vm, int x, int y) {
    for (int i = vm->widget_count - 1; i >= 0; i--) {
        const vscript_widget_t *w = &vm->widgets[i];
        if (!w->active || !w->visible) continue;
        int ww = w->w > 0 ? w->w : (int)(strlen(w->text) * 8 + 4);
        int wh = w->h > 0 ? w->h : 12;
        if (x >= w->x && x < w->x + ww && y >= w->y && y < w->y + wh) {
            return i;
        }
    }
    return -1;
}

/* --------------------------------------------------------------------------
 * Public lifecycle & input
 * -------------------------------------------------------------------------- */
vscript_vm_t *vscript_create(void *arena, size_t arena_size, uint32_t (*time_ms_fn)(void)) {
    if (!arena || arena_size < sizeof(vscript_vm_t) + 65536u) {
        return NULL;
    }
    vscript_vm_t *vm = (vscript_vm_t *)arena;
    memset(vm, 0, sizeof(*vm));
    vm->arena = (uint8_t *)arena;
    vm->arena_size = arena_size;
    vm->arena_used = (sizeof(vscript_vm_t) + 7u) & ~7u;
    vm->time_ms_fn = time_ms_fn;
    vm->status = VS_STATUS_IDLE;
    return vm;
}

bool vscript_load(vscript_vm_t *vm, const char *source, const char *default_title) {
    if (!vm || !source) return false;

    uint8_t *arena = vm->arena;
    size_t arena_size = vm->arena_size;
    uint32_t (*time_fn)(void) = vm->time_ms_fn;

    memset(vm, 0, sizeof(*vm));
    vm->arena = arena;
    vm->arena_size = arena_size;
    vm->arena_used = (sizeof(vscript_vm_t) + 7u) & ~7u;
    vm->time_ms_fn = time_fn;
    vm->start_ms = vm_now_ms(vm);
    vm->rng_state = vm->start_ms ^ 0x56534352u;
    if (vm->rng_state == 0) vm->rng_state = 0x12345678u;

    snprintf(vm->title, sizeof(vm->title), "%s", (default_title && default_title[0]) ? default_title : "VScript");
    vm->req_w = 300;
    vm->req_h = 240;

    vm->code = (vs_instr_t *)vs_arena_alloc(vm, sizeof(vs_instr_t) * VS_MAX_CODE);
    vm->consts = (vs_val_t *)vs_arena_alloc(vm, sizeof(vs_val_t) * VS_MAX_CONSTS);
    if (!vm->code || !vm->consts) return false;

    if (!vs_compile(vm, source)) {
        return false;
    }

    vm->status = VS_STATUS_RUNNING;
    vm->ip = 0;
    vm->sp = 0;
    vm->fp = 0;
    return true;
}

void vscript_stop(vscript_vm_t *vm) {
    if (!vm) return;
    vm->stop_req = true;
}

void vscript_push_mouse(vscript_vm_t *vm, vscript_mouse_evt_t type, int x, int y, bool left_down) {
    if (!vm || (vm->status != VS_STATUS_RUNNING && vm->status != VS_STATUS_WAITING)) return;
    vm->mouse_x = x;
    vm->mouse_y = y;
    vm->mouse_down = left_down;

    if (type == VS_MOUSE_DOWN) {
        vm->sent_down = true;
        if (has_mouse_handler(vm, VS_EV_MDOWN)) {
            evq_push(vm, (vs_queued_ev_t){ VS_EV_MDOWN, -1, x, y });
        }
        int hit = widget_at(vm, x, y);
        if (hit >= 0) {
            if (vm->widgets[hit].kind == VS_WIDGET_BUTTON) {
                vm->widgets[hit].press_until_ms = vm_now_ms(vm) + 90u;
            }
            evq_push(vm, (vs_queued_ev_t){ VS_EV_CLICK, hit, x, y });
        }
    } else if (type == VS_MOUSE_UP) {
        if (vm->sent_down) {
            vm->sent_down = false;
            if (has_mouse_handler(vm, VS_EV_MUP)) {
                evq_push(vm, (vs_queued_ev_t){ VS_EV_MUP, -1, x, y });
            }
        }
    } else if (type == VS_MOUSE_MOVE) {
        if (has_mouse_handler(vm, VS_EV_MMOVE)) {
            evq_push(vm, (vs_queued_ev_t){ VS_EV_MMOVE, -1, x, y });
        }
    }
}

bool vscript_click_widget(vscript_vm_t *vm, int widget_idx) {
    if (!vm || widget_idx < 0 || widget_idx >= vm->widget_count) return false;
    vscript_widget_t *w = &vm->widgets[widget_idx];
    if (!w->active || !w->visible) return false;
    if (w->kind == VS_WIDGET_BUTTON) {
        w->press_until_ms = vm_now_ms(vm) + 90u;
    }
    evq_push(vm, (vs_queued_ev_t){ VS_EV_CLICK, widget_idx, w->x + w->w / 2, w->y + w->h / 2 });
    return true;
}

/* --------------------------------------------------------------------------
 * VM Bytecode Execution Step
 * -------------------------------------------------------------------------- */
static bool run_bytecode_ops(vscript_vm_t *vm, uint32_t max_ops, bool *hit_halt) {
    *hit_halt = false;
    uint32_t ops = 0;

    while (ops < max_ops) {
        if (vm->stop_req) {
            vm->status = VS_STATUS_STOPPED;
            return false;
        }
        if (vm->wait_until_ms != 0u) {
            if ((int32_t)(vm_now_ms(vm) - vm->wait_until_ms) < 0) {
                return true;
            }
            vm->wait_until_ms = 0u;
        }
        if (vm->ip < 0 || vm->ip >= vm->code_len) {
            *hit_halt = true;
            return true;
        }

        vs_instr_t ins = vm->code[vm->ip++];
        int line = ins.line;
        ops++;

        switch ((vs_op_t)ins.op) {
            case OP_CONST:
                if (vm->sp >= VS_STACK_MAX) { vs_set_error(vm, line, "stack overflow"); return false; }
                vm->stack[vm->sp++] = vm->consts[ins.arg];
                break;

            case OP_POP:
                if (vm->sp > 0) vm->sp--;
                break;

            case OP_GET_GLOBAL: {
                int slot = ins.arg;
                if (!vm->global_set[slot]) {
                    vs_set_error(vm, line, "'%s' has no value yet", vm->global_names[slot]);
                    return false;
                }
                if (vm->sp >= VS_STACK_MAX) { vs_set_error(vm, line, "stack overflow"); return false; }
                vm->stack[vm->sp++] = vm->globals[slot];
                break;
            }
            case OP_SET_GLOBAL: {
                int slot = ins.arg;
                vm->globals[slot] = vm->stack[--vm->sp];
                vm->global_set[slot] = true;
                break;
            }
            case OP_GET_LOCAL: {
                int base = vm->frames[vm->fp - 1].base_local;
                vm->stack[vm->sp++] = vm->locals[base + ins.arg];
                break;
            }
            case OP_SET_LOCAL: {
                int base = vm->frames[vm->fp - 1].base_local;
                vm->locals[base + ins.arg] = vm->stack[--vm->sp];
                break;
            }

            case OP_NEG: {
                vs_val_t v = vm->stack[vm->sp - 1];
                if (v.kind != VS_VAL_NUM) { vs_set_error(vm, line, "cannot negate non-number"); return false; }
                vm->stack[vm->sp - 1].as.num = -v.as.num;
                break;
            }
            case OP_ADD: {
                vs_val_t b = vm->stack[--vm->sp];
                vs_val_t a = vm->stack[--vm->sp];
                if (a.kind == VS_VAL_STR || b.kind == VS_VAL_STR) {
                    const char *sa = vs_val_to_str(vm, a);
                    const char *sb = vs_val_to_str(vm, b);
                    if (!sa || !sb) return false;
                    size_t la = strlen(sa), lb = strlen(sb);
                    char *dst = (char *)vs_arena_alloc(vm, la + lb + 1);
                    if (!dst) return false;
                    memcpy(dst, sa, la);
                    memcpy(dst + la, sb, lb);
                    dst[la + lb] = '\0';
                    vm->stack[vm->sp++] = (vs_val_t){ VS_VAL_STR, { .str = dst } };
                } else if (a.kind == VS_VAL_NUM && b.kind == VS_VAL_NUM) {
                    vm->stack[vm->sp++] = (vs_val_t){ VS_VAL_NUM, { .num = a.as.num + b.as.num } };
                } else {
                    vs_set_error(vm, line, "cannot add these values");
                    return false;
                }
                break;
            }
            case OP_SUB:
            case OP_MUL:
            case OP_DIV:
            case OP_MOD: {
                vs_val_t b = vm->stack[--vm->sp];
                vs_val_t a = vm->stack[--vm->sp];
                if (a.kind != VS_VAL_NUM || b.kind != VS_VAL_NUM) {
                    vs_set_error(vm, line, "arithmetic requires numbers");
                    return false;
                }
                double r = 0.0;
                if (ins.op == OP_SUB) r = a.as.num - b.as.num;
                else if (ins.op == OP_MUL) r = a.as.num * b.as.num;
                else {
                    if (b.as.num == 0.0) { vs_set_error(vm, line, "division by zero"); return false; }
                    r = (ins.op == OP_DIV) ? (a.as.num / b.as.num) : fmod(a.as.num, b.as.num);
                }
                vm->stack[vm->sp++] = (vs_val_t){ VS_VAL_NUM, { .num = r } };
                break;
            }

            case OP_EQ:
            case OP_NE:
            case OP_LT:
            case OP_GT:
            case OP_LE:
            case OP_GE: {
                vs_val_t b = vm->stack[--vm->sp];
                vs_val_t a = vm->stack[--vm->sp];
                bool out = false;
                if (a.kind == b.kind) {
                    int cmp = 0;
                    if (a.kind == VS_VAL_NUM) {
                        cmp = (a.as.num < b.as.num) ? -1 : ((a.as.num > b.as.num) ? 1 : 0);
                    } else if (a.kind == VS_VAL_STR) {
                        cmp = strcmp(a.as.str, b.as.str);
                    } else {
                        cmp = (a.as.widget_id < b.as.widget_id) ? -1 : ((a.as.widget_id > b.as.widget_id) ? 1 : 0);
                    }
                    switch ((vs_op_t)ins.op) {
                        case OP_EQ: out = (cmp == 0); break;
                        case OP_NE: out = (cmp != 0); break;
                        case OP_LT: out = (cmp < 0);  break;
                        case OP_GT: out = (cmp > 0);  break;
                        case OP_LE: out = (cmp <= 0); break;
                        case OP_GE: out = (cmp >= 0); break;
                        default: break;
                    }
                } else {
                    if (ins.op == OP_EQ) out = false;
                    else if (ins.op == OP_NE) out = true;
                    else {
                        vs_set_error(vm, line, "a number and a text can not be compared");
                        return false;
                    }
                }
                vm->stack[vm->sp++] = (vs_val_t){ VS_VAL_NUM, { .num = out ? 1.0 : 0.0 } };
                break;
            }

            case OP_NOT: {
                vs_val_t v = vm->stack[--vm->sp];
                vm->stack[vm->sp++] = (vs_val_t){ VS_VAL_NUM, { .num = vs_is_truthy(v) ? 0.0 : 1.0 } };
                break;
            }
            case OP_TO_BOOL: {
                vs_val_t v = vm->stack[vm->sp - 1];
                vm->stack[vm->sp - 1] = (vs_val_t){ VS_VAL_NUM, { .num = vs_is_truthy(v) ? 1.0 : 0.0 } };
                break;
            }

            case OP_JMP:
                vm->ip = ins.arg;
                break;
            case OP_JMP_FALSE: {
                vs_val_t v = vm->stack[--vm->sp];
                if (!vs_is_truthy(v)) vm->ip = ins.arg;
                break;
            }
            case OP_JMP_FALSE_PEEK:
                if (!vs_is_truthy(vm->stack[vm->sp - 1])) vm->ip = ins.arg;
                break;
            case OP_JMP_TRUE_PEEK:
                if (vs_is_truthy(vm->stack[vm->sp - 1])) vm->ip = ins.arg;
                break;

            case OP_CALL_USER: {
                int fi = (ins.arg >> 8) & 0xFF;
                int argc = ins.arg & 0xFF;
                if (vm->fp >= VS_MAX_DEPTH) {
                    vs_set_error(vm, line, "too many calls inside each other (100 at most)");
                    return false;
                }
                int base = vm->fp * VS_MAX_LOCALS;
                for (int i = 0; i < vm->funcs[fi].local_count; i++) {
                    vm->locals[base + i] = (vs_val_t){ VS_VAL_NUM, { .num = 0.0 } };
                }
                for (int i = argc - 1; i >= 0; i--) {
                    vm->locals[base + i] = vm->stack[--vm->sp];
                }
                vm->frames[vm->fp].return_ip = vm->ip;
                vm->frames[vm->fp].base_local = base;
                vm->frames[vm->fp].func_idx = fi;
                vm->fp++;
                vm->ip = vm->funcs[fi].entry_ip;
                break;
            }
            case OP_RETURN: {
                vs_val_t ret = vm->stack[--vm->sp];
                vm->fp--;
                vm->ip = vm->frames[vm->fp].return_ip;
                vm->stack[vm->sp++] = ret;
                break;
            }
            case OP_CALL_BUILTIN: {
                vs_builtin_id_t bi = (vs_builtin_id_t)((ins.arg >> 8) & 0xFF);
                int argc = ins.arg & 0xFF;
                vs_val_t args[VS_MAX_ARGS];
                for (int i = argc - 1; i >= 0; i--) {
                    args[i] = vm->stack[--vm->sp];
                }
                vs_val_t res;
                if (!exec_builtin(vm, bi, args, argc, &res, line)) return false;
                vm->stack[vm->sp++] = res;
                break;
            }

            case OP_PRINT: {
                int argc = ins.arg;
                vs_val_t vals[16];
                for (int i = argc - 1; i >= 0; i--) vals[i] = vm->stack[--vm->sp];
                char buf[516];
                size_t pos = 0;
                buf[0] = '\0';
                for (int i = 0; i < argc; i++) {
                    const char *s = vs_val_to_str(vm, vals[i]);
                    if (!s) return false;
                    if (i > 0 && pos < 510) buf[pos++] = ' ';
                    size_t sl = strlen(s);
                    if (pos + sl > 510) sl = 510 - pos;
                    memcpy(buf + pos, s, sl);
                    pos += sl;
                }
                buf[pos] = '\0';
                vm_console_append(vm, buf);
                break;
            }
            case OP_CLEAR:
                vm->console[0] = '\0';
                vm->console_len = 0;
                break;
            case OP_APP: {
                const char *t = vs_val_to_str(vm, vm->stack[--vm->sp]);
                if (!t) return false;
                snprintf(vm->title, sizeof(vm->title), "%.63s", t);
                break;
            }
            case OP_WINDOW: {
                vs_val_t vh = vm->stack[--vm->sp];
                vs_val_t vw = vm->stack[--vm->sp];
                double dw, dh;
                if (!expect_num(vm, vw, &dw, line) || !expect_num(vm, vh, &dh, line)) return false;
                int w = (int)trunc(dw), h = (int)trunc(dh);
                if (w < 120 || h < 60) {
                    vs_set_error(vm, line, "the window is too small (120 x 60 at least)");
                    return false;
                }
                vm->req_w = w;
                vm->req_h = h;
                vm->has_window = true;
                /* Reset widgets, console, and unset globals holding widget handles */
                vm->widget_count = 0;
                memset(vm->widgets, 0, sizeof(vm->widgets));
                vm->console[0] = '\0';
                vm->console_len = 0;
                vm->console_active = false;
                for (int i = 0; i < vm->global_count; i++) {
                    if (vm->global_set[i] && vm->globals[i].kind == VS_VAL_WIDGET) {
                        vm->global_set[i] = false;
                    }
                }
                break;
            }
            case OP_WAIT: {
                double ms;
                if (!expect_num(vm, vm->stack[--vm->sp], &ms, line)) return false;
                if (ms > 0.0) {
                    vm->wait_until_ms = vm_now_ms(vm) + (uint32_t)ms;
                    return true;
                }
                break;
            }
            case OP_QUIT:
                vm->status = VS_STATUS_FINISHED;
                return false;

            case OP_HALT:
                *hit_halt = true;
                return true;

            case OP_MAKE_WIDGET: {
                vscript_widget_kind_t kind = (vscript_widget_kind_t)((ins.arg >> 16) & 0xFF);
                uint32_t mask = (uint32_t)((ins.arg >> 8) & 0xFF);
                int gslot = ins.arg & 0xFF;

                vs_val_t cvals[7];
                for (int bit = 6; bit >= 0; bit--) {
                    if (mask & (1u << bit)) {
                        cvals[bit] = vm->stack[--vm->sp];
                    }
                }
                if (vm->widget_count >= VS_MAX_WIDGETS) {
                    vs_set_error(vm, line, "too many widgets (64 at most)");
                    return false;
                }
                int id = vm->widget_count++;
                vscript_widget_t *w = &vm->widgets[id];
                memset(w, 0, sizeof(*w));
                w->active = true;
                w->kind = kind;
                w->x = 10;
                w->y = 10;
                w->visible = true;
                w->color = 0x000000;

                if (kind == VS_WIDGET_LABEL) {
                    w->w = 0; w->h = 0; w->bg = -1;
                } else if (kind == VS_WIDGET_BUTTON) {
                    w->w = 120; w->h = 44; w->bg = -1;
                } else if (kind == VS_WIDGET_BOX) {
                    w->w = 40; w->h = 40; w->bg = 0x3060C0;
                } else if (kind == VS_WIDGET_CANVAS) {
                    w->w = 100; w->h = 100; w->bg = 0xFFFFFF;
                }

                double num;
                if (mask & VS_WBIT_X) { if (!expect_num(vm, cvals[0], &num, line)) return false; w->x = (int)trunc(num); }
                if (mask & VS_WBIT_Y) { if (!expect_num(vm, cvals[1], &num, line)) return false; w->y = (int)trunc(num); }
                if (mask & VS_WBIT_W) { if (!expect_num(vm, cvals[2], &num, line)) return false; w->w = (int)trunc(num); w->has_explicit_size = true; }
                if (mask & VS_WBIT_H) { if (!expect_num(vm, cvals[3], &num, line)) return false; w->h = (int)trunc(num); w->has_explicit_size = true; }
                if (mask & VS_WBIT_TEXT) {
                    const char *t = vs_val_to_str(vm, cvals[4]);
                    if (!t) return false;
                    snprintf(w->text, sizeof(w->text), "%s", t);
                }
                if (mask & VS_WBIT_COLOR) {
                    if (!expect_num(vm, cvals[5], &num, line)) return false;
                    w->color = (int32_t)((int64_t)trunc(num) & 0xFFFFFF);
                }
                if (mask & VS_WBIT_BG) {
                    if (!expect_num(vm, cvals[6], &num, line)) return false;
                    w->bg = (int32_t)((int64_t)trunc(num) & 0xFFFFFF);
                }

                if (kind == VS_WIDGET_CANVAS) {
                    if (w->w < 1 || w->w > 1000 || w->h < 1 || w->h > 1000) {
                        vs_set_error(vm, line, "canvas size must be 1..1000");
                        return false;
                    }
                    size_t npx = (size_t)w->w * (size_t)w->h;
                    w->pixels = (uint16_t *)vs_arena_alloc(vm, npx * sizeof(uint16_t));
                    if (!w->pixels) return false;
                    uint16_t fill = vscript_rgb888_to_565((uint32_t)(w->bg & 0xFFFFFF));
                    for (size_t i = 0; i < npx; i++) w->pixels[i] = fill;
                }

                vm->globals[gslot] = (vs_val_t){ VS_VAL_WIDGET, { .widget_id = id } };
                vm->global_set[gslot] = true;
                break;
            }

            case OP_GET_PROP: {
                vs_val_t target = vm->stack[--vm->sp];
                if (target.kind != VS_VAL_WIDGET || target.as.widget_id < 0 || target.as.widget_id >= vm->widget_count) {
                    vs_set_error(vm, line, "property access requires a widget");
                    return false;
                }
                vscript_widget_t *w = &vm->widgets[target.as.widget_id];
                vs_val_t out = { VS_VAL_NUM, { .num = 0.0 } };
                switch ((vs_prop_t)ins.arg) {
                    case VS_PROP_TEXT:
                        out.kind = VS_VAL_STR;
                        out.as.str = vs_arena_strdup(vm, w->text, strlen(w->text));
                        break;
                    case VS_PROP_X: out.as.num = (double)w->x; break;
                    case VS_PROP_Y: out.as.num = (double)w->y; break;
                    case VS_PROP_W: out.as.num = (double)(w->w > 0 ? w->w : (int)(strlen(w->text) * 8)); break;
                    case VS_PROP_H: out.as.num = (double)(w->h > 0 ? w->h : 12); break;
                    case VS_PROP_VISIBLE: out.as.num = w->visible ? 1.0 : 0.0; break;
                    case VS_PROP_COLOR: out.as.num = (double)(w->color & 0xFFFFFF); break;
                    case VS_PROP_BG: out.as.num = (double)(w->bg < 0 ? 0 : (w->bg & 0xFFFFFF)); break;
                }
                vm->stack[vm->sp++] = out;
                break;
            }
            case OP_SET_PROP: {
                vs_val_t val = vm->stack[--vm->sp];
                vs_val_t target = vm->stack[--vm->sp];
                if (target.kind != VS_VAL_WIDGET || target.as.widget_id < 0 || target.as.widget_id >= vm->widget_count) {
                    vs_set_error(vm, line, "property assignment requires a widget");
                    return false;
                }
                vscript_widget_t *w = &vm->widgets[target.as.widget_id];
                double num;
                switch ((vs_prop_t)ins.arg) {
                    case VS_PROP_TEXT: {
                        const char *t = vs_val_to_str(vm, val);
                        if (!t) return false;
                        snprintf(w->text, sizeof(w->text), "%s", t);
                        break;
                    }
                    case VS_PROP_X: if (!expect_num(vm, val, &num, line)) return false; w->x = (int)trunc(num); break;
                    case VS_PROP_Y: if (!expect_num(vm, val, &num, line)) return false; w->y = (int)trunc(num); break;
                    case VS_PROP_W:
                        if (w->kind == VS_WIDGET_CANVAS) { vs_set_error(vm, line, "a canvas keeps its size"); return false; }
                        if (!expect_num(vm, val, &num, line)) return false;
                        w->w = (int)trunc(num); w->has_explicit_size = true;
                        break;
                    case VS_PROP_H:
                        if (w->kind == VS_WIDGET_CANVAS) { vs_set_error(vm, line, "a canvas keeps its size"); return false; }
                        if (!expect_num(vm, val, &num, line)) return false;
                        w->h = (int)trunc(num); w->has_explicit_size = true;
                        break;
                    case VS_PROP_VISIBLE: w->visible = vs_is_truthy(val); break;
                    case VS_PROP_COLOR:
                        if (!expect_num(vm, val, &num, line)) return false;
                        w->color = (int32_t)((int64_t)trunc(num) & 0xFFFFFF);
                        break;
                    case VS_PROP_BG:
                        if (!expect_num(vm, val, &num, line)) return false;
                        w->bg = (int32_t)((int64_t)trunc(num) & 0xFFFFFF);
                        break;
                }
                break;
            }

            case OP_FOR_INIT: {
                /* Stack: [..., from, to, step] -> leaves [..., to, step, cond] */
                vs_val_t vstep = vm->stack[--vm->sp];
                vs_val_t vto   = vm->stack[--vm->sp];
                vs_val_t vfrom = vm->stack[--vm->sp];
                double dfrom, dto, dstep;
                if (!expect_num(vm, vfrom, &dfrom, line) ||
                    !expect_num(vm, vto, &dto, line) ||
                    !expect_num(vm, vstep, &dstep, line)) return false;
                if (dstep == 0.0) {
                    vs_set_error(vm, line, "step 0 would go on for ever");
                    return false;
                }
                bool is_loc = (ins.arg & (1 << 15)) != 0;
                int slot = ins.arg & 0x7FFF;
                if (is_loc) {
                    vm->locals[vm->frames[vm->fp - 1].base_local + slot] = (vs_val_t){ VS_VAL_NUM, { .num = dfrom } };
                } else {
                    vm->globals[slot] = (vs_val_t){ VS_VAL_NUM, { .num = dfrom } };
                    vm->global_set[slot] = true;
                }
                vm->stack[vm->sp++] = vto;
                vm->stack[vm->sp++] = vstep;
                bool cont = (dstep > 0.0) ? (dfrom <= dto) : (dfrom >= dto);
                vm->stack[vm->sp++] = (vs_val_t){ VS_VAL_NUM, { .num = cont ? 1.0 : 0.0 } };
                break;
            }
            case OP_FOR_STEP: {
                /* Stack top: [..., to, step] */
                double dstep = vm->stack[vm->sp - 1].as.num;
                double dto   = vm->stack[vm->sp - 2].as.num;
                bool is_loc = (ins.arg & (1 << 15)) != 0;
                int slot = ins.arg & 0x7FFF;
                vs_val_t cur = is_loc ? vm->locals[vm->frames[vm->fp - 1].base_local + slot] : vm->globals[slot];
                double dv = (cur.kind == VS_VAL_NUM) ? (cur.as.num + dstep) : dstep;
                if (is_loc) {
                    vm->locals[vm->frames[vm->fp - 1].base_local + slot] = (vs_val_t){ VS_VAL_NUM, { .num = dv } };
                } else {
                    vm->globals[slot] = (vs_val_t){ VS_VAL_NUM, { .num = dv } };
                    vm->global_set[slot] = true;
                }
                bool cont = (dstep > 0.0) ? (dv <= dto) : (dv >= dto);
                vm->stack[vm->sp++] = (vs_val_t){ VS_VAL_NUM, { .num = cont ? 1.0 : 0.0 } };
                break;
            }
        }
    }
    return true;
}

static void init_timers_once(vscript_vm_t *vm) {
    if (vm->timers_inited) return;
    vm->timers_inited = true;
    uint32_t now = vm_now_ms(vm);

    for (int i = 0; i < vm->handler_count; i++) {
        vs_event_handler_t *h = &vm->handlers[i];
        if (h->kind != VS_EV_TIMER) continue;

        vm->ip = h->timer_expr_ip;
        vm->sp = 0;
        vm->fp = 0;
        bool halted = false;
        if (!run_bytecode_ops(vm, 1024u, &halted) || !halted || vm->sp < 1 || vm->stack[vm->sp - 1].kind != VS_VAL_NUM) {
            if (vm->status != VS_STATUS_ERROR) {
                vs_set_error(vm, 0, "timer interval must be a number");
            }
            return;
        }
        int ms = (int)trunc(vm->stack[vm->sp - 1].as.num);
        if (ms < 10) ms = 10;
        h->period_ms = (uint32_t)ms;
        h->next_due_ms = now + h->period_ms;
    }
}

static bool handler_matches_ev(const vscript_vm_t *vm, const vs_event_handler_t *h, const vs_queued_ev_t *ev) {
    if (h->kind != ev->kind) return false;
    if (h->kind == VS_EV_CLICK) {
        if (h->target_global < 0 || !vm->global_set[h->target_global]) return false;
        vs_val_t v = vm->globals[h->target_global];
        return v.kind == VS_VAL_WIDGET && v.as.widget_id == ev->widget_id;
    }
    return true;
}

vscript_status_t vscript_step(vscript_vm_t *vm, uint32_t max_ops) {
    if (!vm) return VS_STATUS_IDLE;
    if (vm->status == VS_STATUS_IDLE || vm->status == VS_STATUS_FINISHED ||
        vm->status == VS_STATUS_STOPPED || vm->status == VS_STATUS_ERROR) {
        return vm->status;
    }
    if (vm->stop_req) {
        vm->status = VS_STATUS_STOPPED;
        return vm->status;
    }
    if (max_ops == 0) max_ops = 256u;

    /* Phase 1: Top-level execution */
    if (!vm->top_level_done) {
        bool halted = false;
        if (!run_bytecode_ops(vm, max_ops, &halted)) {
            return vm->status;
        }
        if (halted) {
            vm->top_level_done = true;
            if (vm->handler_count == 0) {
                vm->status = VS_STATUS_FINISHED;
                return vm->status;
            }
            init_timers_once(vm);
            if (vm->status == VS_STATUS_ERROR) return vm->status;
            vm->status = VS_STATUS_WAITING;
        }
        return vm->status;
    }

    /* Phase 2: Continue currently running event handler */
    if (vm->in_handler) {
        bool halted = false;
        if (!run_bytecode_ops(vm, max_ops, &halted)) {
            return vm->status;
        }
        if (halted) {
            vm->in_handler = false;
        }
        return vm->status;
    }

    /* Phase 3: Dispatch remaining matching handlers for active queued event */
    if (vm->has_active_ev) {
        while (vm->pending_handler_idx < vm->handler_count) {
            int idx = vm->pending_handler_idx++;
            if (handler_matches_ev(vm, &vm->handlers[idx], &vm->active_ev)) {
                vm->in_handler = true;
                vm->ip = vm->handlers[idx].entry_ip;
                vm->sp = 0;
                vm->fp = 0;
                vm->status = VS_STATUS_RUNNING;
                bool halted = false;
                if (!run_bytecode_ops(vm, max_ops, &halted)) return vm->status;
                if (halted) vm->in_handler = false;
                return vm->status;
            }
        }
        vm->has_active_ev = false;
    }

    /* Phase 4: Check due timers first (non-catching-up) */
    uint32_t now = vm_now_ms(vm);
    for (int i = 0; i < vm->handler_count; i++) {
        vs_event_handler_t *h = &vm->handlers[i];
        if (h->kind == VS_EV_TIMER && (int32_t)(now - h->next_due_ms) >= 0) {
            h->next_due_ms = now + h->period_ms;
            vm->in_handler = true;
            vm->ip = h->entry_ip;
            vm->sp = 0;
            vm->fp = 0;
            vm->status = VS_STATUS_RUNNING;
            bool halted = false;
            if (!run_bytecode_ops(vm, max_ops, &halted)) return vm->status;
            if (halted) vm->in_handler = false;
            return vm->status;
        }
    }

    /* Phase 5: Pop next queued input event */
    vs_queued_ev_t ev;
    if (evq_pop(vm, &ev)) {
        vm->active_ev = ev;
        vm->has_active_ev = true;
        vm->pending_handler_idx = 0;
        return vscript_step(vm, max_ops);
    }

    vm->status = VS_STATUS_WAITING;
    return vm->status;
}

/* --------------------------------------------------------------------------
 * Inspection accessors
 * -------------------------------------------------------------------------- */
vscript_status_t vscript_status(const vscript_vm_t *vm) { return vm ? vm->status : VS_STATUS_IDLE; }
const char *vscript_title(const vscript_vm_t *vm) { return vm ? vm->title : ""; }
void vscript_window_size(const vscript_vm_t *vm, int *w, int *h, bool *has_explicit) {
    if (!vm) return;
    if (w) *w = vm->req_w;
    if (h) *h = vm->req_h;
    if (has_explicit) *has_explicit = vm->has_window;
}
bool vscript_uses_pointer(const vscript_vm_t *vm) { return vm ? vm->uses_pointer : false; }
const char *vscript_console(const vscript_vm_t *vm, bool *active) {
    if (active) *active = vm ? vm->console_active : false;
    return vm ? vm->console : "";
}
int vscript_widget_count(const vscript_vm_t *vm) { return vm ? vm->widget_count : 0; }
const vscript_widget_t *vscript_widget_get(const vscript_vm_t *vm, int idx) {
    if (!vm || idx < 0 || idx >= vm->widget_count) return NULL;
    return &vm->widgets[idx];
}
int vscript_error_line(const vscript_vm_t *vm) { return vm ? vm->error_line : 0; }
const char *vscript_error_msg(const vscript_vm_t *vm) { return vm ? vm->error_msg : ""; }

bool vscript_get_global_num(const vscript_vm_t *vm, const char *name, double *out) {
    if (!vm || !name) return false;
    for (int i = 0; i < vm->global_count; i++) {
        if (vm->global_set[i] && strcmp(vm->global_names[i], name) == 0 && vm->globals[i].kind == VS_VAL_NUM) {
            if (out) *out = vm->globals[i].as.num;
            return true;
        }
    }
    return false;
}

bool vscript_get_global_str(const vscript_vm_t *vm, const char *name, const char **out) {
    if (!vm || !name) return false;
    for (int i = 0; i < vm->global_count; i++) {
        if (vm->global_set[i] && strcmp(vm->global_names[i], name) == 0 && vm->globals[i].kind == VS_VAL_STR) {
            if (out) *out = vm->globals[i].as.str;
            return true;
        }
    }
    return false;
}
