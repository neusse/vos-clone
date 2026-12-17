#include "apps/apps.h"
#include "gui/gfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char display[20];
    double acc;
    char pending_op;
    bool fresh_entry;
} calc_state_t;

static calc_state_t s_calc;

static void calc_reset(calc_state_t *c) {
    snprintf(c->display, sizeof(c->display), "0");
    c->acc = 0.0;
    c->pending_op = 0;
    c->fresh_entry = true;
}

static void calc_format(calc_state_t *c, double val) {
    snprintf(c->display, sizeof(c->display), "%.10g", val);
}

static void calc_apply(calc_state_t *c) {
    double cur = strtod(c->display, NULL);
    switch (c->pending_op) {
        case '+': c->acc += cur; break;
        case '-': c->acc -= cur; break;
        case '*': c->acc *= cur; break;
        case '/':
            if (cur == 0.0) {
                snprintf(c->display, sizeof(c->display), "Err");
                c->acc = 0.0;
                c->pending_op = 0;
                c->fresh_entry = true;
                return;
            }
            c->acc /= cur;
            break;
        default:
            c->acc = cur;
            break;
    }
    calc_format(c, c->acc);
    c->fresh_entry = true;
}

static void calc_press(calc_state_t *c, char ch) {
    if (ch == 'C' || ch == 'c') {
        calc_reset(c);
        return;
    }
    if ((ch >= '0' && ch <= '9') || ch == '.') {
        if (c->fresh_entry || strcmp(c->display, "Err") == 0) {
            if (ch == '.') snprintf(c->display, sizeof(c->display), "0.");
            else snprintf(c->display, sizeof(c->display), "%c", ch);
            c->fresh_entry = false;
        } else {
            if (ch == '.' && strchr(c->display, '.') != NULL) return;
            size_t len = strlen(c->display);
            if (len < sizeof(c->display) - 2) {
                c->display[len] = ch;
                c->display[len + 1] = '\0';
            }
        }
        return;
    }
    if (ch == '+' || ch == '-' || ch == '*' || ch == '/') {
        if (!c->fresh_entry && c->pending_op != 0) {
            calc_apply(c);
        } else {
            c->acc = strtod(c->display, NULL);
            c->fresh_entry = true;
        }
        c->pending_op = ch;
        return;
    }
    if (ch == '=') {
        calc_apply(c);
        c->pending_op = 0;
    }
}

static const char *CALC_KEYS[4][4] = {
    { "7", "8", "9", "/" },
    { "4", "5", "6", "*" },
    { "1", "2", "3", "-" },
    { "C", "0", "=", "+" }
};

static void calc_open(vos_window_t *win) {
    calc_reset(&s_calc);
    win->user_data = &s_calc;
}

static void calc_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)ch;
    calc_state_t *c = (calc_state_t *)win->user_data;

    /* Display box */
    gfx_panel_sunken((int16_t)(cx + 6), (int16_t)(cy + 6), (int16_t)(cw - 12), 24, th, th->field_bg);
    int len = (int)strlen(c->display);
    int16_t tx = (int16_t)(cx + cw - 12 - len * 8);
    if (tx < cx + 10) tx = (int16_t)(cx + 10);
    gfx_text(tx, (int16_t)(cy + 14), c->display, th->field_text);

    /* 4x4 keypad */
    int16_t bw = (int16_t)((cw - 12 - 12) / 4);
    int16_t bh = 26;
    for (int r = 0; r < 4; r++) {
        for (int col = 0; col < 4; col++) {
            int16_t bx = (int16_t)(cx + 6 + col * (bw + 4));
            int16_t by = (int16_t)(cy + 36 + r * (bh + 4));
            bool hl = (col == 3 || (r == 3 && col == 2));
            gfx_button(bx, by, bw, bh, CALC_KEYS[r][col], th, false, hl);
        }
    }
}

static void calc_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)ch;
    calc_state_t *c = (calc_state_t *)win->user_data;

    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        int16_t bw = (int16_t)((cw - 12 - 12) / 4);
        int16_t bh = 26;
        for (int r = 0; r < 4; r++) {
            for (int col = 0; col < 4; col++) {
                vos_rect_t br = {
                    (int16_t)(cx + 6 + col * (bw + 4)),
                    (int16_t)(cy + 36 + r * (bh + 4)),
                    bw, bh
                };
                if (vos_rect_contains(br, evt->x, evt->y)) {
                    calc_press(c, CALC_KEYS[r][col][0]);
                    hal_beep(1200, 12);
                    return;
                }
            }
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_ENTER) {
            calc_press(c, '=');
            hal_beep(1320, 15);
        } else if (evt->key == VOS_KEY_BACKSPACE) {
            size_t len = strlen(c->display);
            if (!c->fresh_entry && len > 1) {
                c->display[len - 1] = '\0';
            } else {
                snprintf(c->display, sizeof(c->display), "0");
                c->fresh_entry = true;
            }
        } else if (evt->key < 128) {
            calc_press(c, (char)evt->key);
        }
    }
}

static const vos_app_desc_t s_calc_app = {
    .id          = "calc",
    .name        = "Calculator",
    .short_label = "Calc",
    .category    = VOS_CAT_UTILITIES,
    .default_w   = 168,
    .default_h   = 180,
    .on_open     = calc_open,
    .on_close    = NULL,
    .on_draw     = calc_draw,
    .on_event    = calc_event
};

const vos_app_desc_t *app_calc_desc(void) {
    return &s_calc_app;
}
