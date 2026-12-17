#include "apps/apps.h"
#include "gui/gfx.h"

#include <stdio.h>
#include <string.h>

#define NOTEPAD_MAX_LEN 1024

typedef struct {
    char buf[NOTEPAD_MAX_LEN];
    size_t len;
} notepad_state_t;

static notepad_state_t s_notepad;
static bool s_notepad_inited = false;

static void notepad_open(vos_window_t *win) {
    if (!s_notepad_inited) {
        snprintf(s_notepad.buf, sizeof(s_notepad.buf),
                 "Welcome to V OS!\n\n"
                 "PicoCalc Controls:\n"
                 "- F1: Toggle Cursor/Key\n"
                 "- F2: Apps Menu\n"
                 "- Alt+Tab: Switch Win\n"
                 "\nType here directly...");
        s_notepad.len = strlen(s_notepad.buf);
        s_notepad_inited = true;
    }
    win->user_data = &s_notepad;
}

static void notepad_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    notepad_state_t *n = (notepad_state_t *)win->user_data;

    /* Status bar */
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "Chars: %u/%u", (unsigned)n->len, (unsigned)(NOTEPAD_MAX_LEN - 1));
    gfx_text((int16_t)(cx + 4), (int16_t)(cy + 3), hdr, th->text_dim);
    gfx_button((int16_t)(cx + cw - 46), (int16_t)(cy + 1), 42, 14, "Clear", th, false, false);

    /* Text canvas */
    int16_t ex = (int16_t)(cx + 4);
    int16_t ey = (int16_t)(cy + 18);
    int16_t ew = (int16_t)(cw - 8);
    int16_t eh = (int16_t)(ch - 22);
    gfx_panel_sunken(ex, ey, ew, eh, th, th->field_bg);

    int max_cols = (ew - 8) / 8;
    if (max_cols < 1) max_cols = 1;
    int col = 0;
    int16_t tx = (int16_t)(ex + 4);
    int16_t ty = (int16_t)(ey + 4);

    for (size_t i = 0; i < n->len; i++) {
        char c = n->buf[i];
        if (c == '\n') {
            col = 0;
            tx = (int16_t)(ex + 4);
            ty = (int16_t)(ty + 10);
            continue;
        }
        if (col >= max_cols) {
            col = 0;
            tx = (int16_t)(ex + 4);
            ty = (int16_t)(ty + 10);
        }
        if (ty + 8 <= ey + eh - 2) {
            gfx_char(tx, ty, c, th->field_text);
        }
        tx = (int16_t)(tx + 8);
        col++;
    }

    /* Blinking text caret */
    if (((hal_millis() / 450u) & 1u) == 0 && ty + 8 <= ey + eh - 2) {
        gfx_fill_rect(tx, ty, 2, 8, th->accent);
    }
}

static void notepad_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)ch;
    notepad_state_t *n = (notepad_state_t *)win->user_data;

    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        vos_rect_t r_clr = { (int16_t)(cx + cw - 46), (int16_t)(cy + 1), 42, 14 };
        if (vos_rect_contains(r_clr, evt->x, evt->y)) {
            n->buf[0] = '\0';
            n->len = 0;
            hal_beep(660, 15);
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_BACKSPACE) {
            if (n->len > 0) {
                n->buf[--n->len] = '\0';
            }
        } else if (evt->key == VOS_KEY_ENTER) {
            if (n->len + 1 < NOTEPAD_MAX_LEN) {
                n->buf[n->len++] = '\n';
                n->buf[n->len] = '\0';
            }
        } else if (evt->key >= 32 && evt->key <= 126) {
            if (n->len + 1 < NOTEPAD_MAX_LEN) {
                n->buf[n->len++] = (char)evt->key;
                n->buf[n->len] = '\0';
            }
        }
    }
}

static const vos_app_desc_t s_notepad_app = {
    .id          = "notepad",
    .name        = "Text Pad",
    .short_label = "Notes",
    .category    = VOS_CAT_UTILITIES,
    .default_w   = 230,
    .default_h   = 180,
    .on_open     = notepad_open,
    .on_close    = NULL,
    .on_draw     = notepad_draw,
    .on_event    = notepad_event
};

const vos_app_desc_t *app_notepad_desc(void) {
    return &s_notepad_app;
}
