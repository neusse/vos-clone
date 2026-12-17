#include "apps/apps.h"
#include "core/vos_fs.h"
#include "gui/gfx.h"

#include <stdio.h>
#include <string.h>

#define NOTEPAD_MAX_LEN 2048

typedef struct {
    char path[VOS_FS_MAX_PATH];
    char buf[NOTEPAD_MAX_LEN];
    size_t len;
    char status[24];
} notepad_state_t;

static notepad_state_t s_notepad;
static bool s_notepad_inited = false;

static void notepad_init_default(void) {
    snprintf(s_notepad.path, sizeof(s_notepad.path), "/Notes/welcome.txt");
    snprintf(s_notepad.buf, sizeof(s_notepad.buf),
             "Welcome to V OS!\n\n"
             "PicoCalc Controls:\n"
             "- F1: Cursor/Key mode\n"
             "- F2: Apps Menu\n"
             "- Alt+Tab: Switch Win\n"
             "\nClick Save to write SD.");
    s_notepad.len = strlen(s_notepad.buf);
    s_notepad.status[0] = '\0';
    s_notepad_inited = true;
}

void app_notepad_open_file(const char *path) {
    if (!path || !path[0]) return;
    snprintf(s_notepad.path, sizeof(s_notepad.path), "%s", path);
    s_notepad.buf[0] = '\0';
    s_notepad.len = 0;
    s_notepad_inited = true;

    if (!vos_fs_is_mounted()) {
        snprintf(s_notepad.status, sizeof(s_notepad.status), "No SD");
        return;
    }

    vos_file_t *f = NULL;
    if (vos_fs_open(path, VOS_FS_READ, &f) == VOS_FS_OK) {
        size_t n = 0;
        if (vos_fs_read(f, s_notepad.buf, NOTEPAD_MAX_LEN - 1, &n) == VOS_FS_OK) {
            s_notepad.buf[n] = '\0';
            s_notepad.len = n;
            snprintf(s_notepad.status, sizeof(s_notepad.status), "Loaded");
        } else {
            snprintf(s_notepad.status, sizeof(s_notepad.status), "Read err");
        }
        vos_fs_close(f);
    } else {
        snprintf(s_notepad.status, sizeof(s_notepad.status), "New file");
    }
}

static void notepad_save(notepad_state_t *n) {
    if (!vos_fs_is_mounted()) {
        snprintf(n->status, sizeof(n->status), "No SD");
        hal_beep(260, 40);
        return;
    }
    vos_file_t *f = NULL;
    if (vos_fs_open(n->path, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f) == VOS_FS_OK) {
        size_t written = 0;
        vos_fs_err_t err = vos_fs_write(f, n->buf, n->len, &written);
        vos_fs_close(f);
        if (err == VOS_FS_OK) {
            snprintf(n->status, sizeof(n->status), "Saved!");
            hal_beep(1175, 25);
            return;
        }
    }
    snprintf(n->status, sizeof(n->status), "Save err");
    hal_beep(260, 40);
}

static void notepad_open(vos_window_t *win) {
    if (!s_notepad_inited) {
        notepad_init_default();
    }
    win->user_data = &s_notepad;
}

static void notepad_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    notepad_state_t *n = (notepad_state_t *)win->user_data;

    /* Status & Save/Clear buttons */
    const char *base = strrchr(n->path, '/');
    base = base ? base + 1 : n->path;
    char hdr[48];
    if (n->status[0]) {
        snprintf(hdr, sizeof(hdr), "%.10s [%.10s]", base, n->status);
    } else {
        snprintf(hdr, sizeof(hdr), "%.14s", base);
    }
    gfx_text((int16_t)(cx + 4), (int16_t)(cy + 3), hdr, th->text_dim);
    gfx_button((int16_t)(cx + cw - 88), (int16_t)(cy + 1), 40, 14, "Save", th, false, false);
    gfx_button((int16_t)(cx + cw - 44), (int16_t)(cy + 1), 40, 14, "Clr", th, false, false);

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
        if (c == '\r') continue;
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
        vos_rect_t r_save = { (int16_t)(cx + cw - 88), (int16_t)(cy + 1), 40, 14 };
        vos_rect_t r_clr  = { (int16_t)(cx + cw - 44), (int16_t)(cy + 1), 40, 14 };
        if (vos_rect_contains(r_save, evt->x, evt->y)) {
            notepad_save(n);
            return;
        }
        if (vos_rect_contains(r_clr, evt->x, evt->y)) {
            n->buf[0] = '\0';
            n->len = 0;
            n->status[0] = '\0';
            hal_beep(660, 15);
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if ((evt->mods & 0x02u) && (evt->key == 's' || evt->key == 'S')) {
            notepad_save(n);
            return;
        }
        if (evt->key == VOS_KEY_BACKSPACE) {
            if (n->len > 0) {
                n->buf[--n->len] = '\0';
                n->status[0] = '\0';
            }
        } else if (evt->key == VOS_KEY_ENTER) {
            if (n->len + 1 < NOTEPAD_MAX_LEN) {
                n->buf[n->len++] = '\n';
                n->buf[n->len] = '\0';
                n->status[0] = '\0';
            }
        } else if (evt->key >= 32 && evt->key <= 126) {
            if (n->len + 1 < NOTEPAD_MAX_LEN) {
                n->buf[n->len++] = (char)evt->key;
                n->buf[n->len] = '\0';
                n->status[0] = '\0';
            }
        }
    }
}

static const vos_app_desc_t s_notepad_app = {
    .id          = "notepad",
    .name        = "Text Pad",
    .short_label = "Notes",
    .category    = VOS_CAT_UTILITIES,
    .default_w   = 236,
    .default_h   = 186,
    .on_open     = notepad_open,
    .on_close    = NULL,
    .on_draw     = notepad_draw,
    .on_event    = notepad_event
};

const vos_app_desc_t *app_notepad_desc(void) {
    return &s_notepad_app;
}
