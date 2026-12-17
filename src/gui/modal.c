#include "gui/modal.h"
#include "gui/gfx.h"
#include "gui/wm.h"
#include "core/vos_fs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MODAL_MAX_ENTRIES 48
#define MODAL_ROW_H       14

typedef enum {
    MODAL_NONE = 0,
    MODAL_CONFIRM,
    MODAL_OPEN,
    MODAL_SAVE
} modal_kind_t;

typedef struct {
    modal_kind_t kind;
    char title[32];
    char message[96];
    char ok_label[16];

    modal_confirm_cb_t confirm_cb;
    modal_path_cb_t    path_cb;
    void              *ctx;

    int btn_focus; /* 0 = OK/Open/Save, 1 = Cancel */

    /* File browser state (OPEN / SAVE) */
    char cwd[VOS_FS_MAX_PATH];
    char ext_filter[16];
    vos_fs_dirent_t entries[MODAL_MAX_ENTRIES];
    int count;
    int selected;
    int scroll;

    /* Save As filename input */
    char filename[64];
    size_t filename_len;
    bool focus_filename; /* In SAVE mode: true = typing filename, false = browsing list */

    /* Pending overwrite confirm when saving over an existing file */
    char pending_save_path[VOS_FS_MAX_PATH];
    modal_path_cb_t pending_save_cb;
    void *pending_save_ctx;
} modal_state_t;

static modal_state_t s_m;

static bool has_ext(const char *name, const char *ext) {
    if (!ext || !ext[0]) return true;
    size_t nlen = strlen(name);
    size_t elen = strlen(ext);
    if (nlen < elen) return false;
    for (size_t i = 0; i < elen; i++) {
        char a = name[nlen - elen + i];
        char b = ext[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return false;
    }
    return true;
}

static int compare_dirent(const void *a, const void *b) {
    const vos_fs_dirent_t *da = (const vos_fs_dirent_t *)a;
    const vos_fs_dirent_t *db = (const vos_fs_dirent_t *)b;
    if (da->is_dir != db->is_dir) return da->is_dir ? -1 : 1;
    return strcmp(da->name, db->name);
}

static void modal_join_path(const char *dir, const char *name, char *out, size_t out_size) {
    if (out_size == 0) return;
    size_t dlen = strlen(dir);
    size_t nlen = strlen(name);
    size_t pos = 0;
    if (strcmp(dir, "/") == 0) {
        if (pos + 1 < out_size) out[pos++] = '/';
    } else {
        size_t copy = dlen < (out_size - 1) ? dlen : (out_size - 1);
        memcpy(out, dir, copy);
        pos = copy;
        if (pos + 1 < out_size) out[pos++] = '/';
    }
    if (pos < out_size - 1) {
        size_t rem = (out_size - 1) - pos;
        size_t copy = nlen < rem ? nlen : rem;
        memcpy(out + pos, name, copy);
        pos += copy;
    }
    out[pos] = '\0';
}

static void modal_refresh_dir(void) {
    s_m.count = 0;
    s_m.selected = 0;
    s_m.scroll = 0;
    if (!vos_fs_is_mounted()) return;

    vos_dir_t *d = NULL;
    if (vos_fs_opendir(s_m.cwd, &d) != VOS_FS_OK) {
        snprintf(s_m.cwd, sizeof(s_m.cwd), "/");
        if (vos_fs_opendir(s_m.cwd, &d) != VOS_FS_OK) return;
    }

    bool has = false;
    vos_fs_dirent_t ent;
    while (s_m.count < MODAL_MAX_ENTRIES && vos_fs_readdir(d, &ent, &has) == VOS_FS_OK && has) {
        if (!ent.is_dir && s_m.ext_filter[0] && !has_ext(ent.name, s_m.ext_filter)) {
            continue;
        }
        s_m.entries[s_m.count++] = ent;
    }
    vos_fs_closedir(d);

    if (s_m.count > 1) {
        qsort(s_m.entries, (size_t)s_m.count, sizeof(s_m.entries[0]), compare_dirent);
    }
}

static void modal_go_up(void) {
    if (strcmp(s_m.cwd, "/") == 0) return;
    char *slash = strrchr(s_m.cwd, '/');
    if (!slash || slash == s_m.cwd) {
        snprintf(s_m.cwd, sizeof(s_m.cwd), "/");
    } else {
        *slash = '\0';
    }
    modal_refresh_dir();
}

void modal_init(void) {
    memset(&s_m, 0, sizeof(s_m));
}

bool modal_is_open(void) {
    return s_m.kind != MODAL_NONE;
}

void modal_close(void) {
    s_m.kind = MODAL_NONE;
    wm_mark_dirty();
}

void modal_confirm(const char *title, const char *message, const char *ok_label,
                   modal_confirm_cb_t cb, void *ctx) {
    memset(&s_m, 0, sizeof(s_m));
    s_m.kind = MODAL_CONFIRM;
    snprintf(s_m.title, sizeof(s_m.title), "%s", title ? title : "Confirm");
    snprintf(s_m.message, sizeof(s_m.message), "%s", message ? message : "Are you sure?");
    snprintf(s_m.ok_label, sizeof(s_m.ok_label), "%s", ok_label ? ok_label : "OK");
    s_m.confirm_cb = cb;
    s_m.ctx = ctx;
    s_m.btn_focus = 0;
    wm_mark_dirty();
}

void modal_open_file(const char *title, const char *start_dir, const char *ext_filter,
                     modal_path_cb_t cb, void *ctx) {
    memset(&s_m, 0, sizeof(s_m));
    s_m.kind = MODAL_OPEN;
    snprintf(s_m.title, sizeof(s_m.title), "%s", title ? title : "Open File");
    snprintf(s_m.cwd, sizeof(s_m.cwd), "%s", (start_dir && start_dir[0]) ? start_dir : "/");
    if (ext_filter) {
        snprintf(s_m.ext_filter, sizeof(s_m.ext_filter), "%s", ext_filter);
    }
    s_m.path_cb = cb;
    s_m.ctx = ctx;
    modal_refresh_dir();
    wm_mark_dirty();
}

void modal_save_file(const char *title, const char *start_dir, const char *default_name,
                     modal_path_cb_t cb, void *ctx) {
    memset(&s_m, 0, sizeof(s_m));
    s_m.kind = MODAL_SAVE;
    snprintf(s_m.title, sizeof(s_m.title), "%s", title ? title : "Save As");
    snprintf(s_m.cwd, sizeof(s_m.cwd), "%s", (start_dir && start_dir[0]) ? start_dir : "/");
    snprintf(s_m.filename, sizeof(s_m.filename), "%s",
             (default_name && default_name[0]) ? default_name : "untitled.txt");
    s_m.filename_len = strlen(s_m.filename);
    s_m.focus_filename = true;
    s_m.path_cb = cb;
    s_m.ctx = ctx;
    modal_refresh_dir();
    wm_mark_dirty();
}

static void finish_confirm(bool confirmed) {
    modal_confirm_cb_t cb = s_m.confirm_cb;
    void *ctx = s_m.ctx;
    s_m.kind = MODAL_NONE;
    wm_mark_dirty();
    hal_beep(confirmed ? 1046 : 440, 18);
    if (cb) cb(confirmed, ctx);
}

static void overwrite_confirm_cb(bool confirmed, void *ctx) {
    (void)ctx;
    if (confirmed && s_m.pending_save_cb && s_m.pending_save_path[0]) {
        modal_path_cb_t cb = s_m.pending_save_cb;
        void *pctx = s_m.pending_save_ctx;
        char path[VOS_FS_MAX_PATH];
        snprintf(path, sizeof(path), "%s", s_m.pending_save_path);
        s_m.pending_save_cb = NULL;
        s_m.pending_save_path[0] = '\0';
        cb(path, pctx);
    }
}

static void try_commit_save(void) {
    if (s_m.filename_len == 0) {
        hal_beep(260, 30);
        return;
    }
    /* Reject '/' or '..' in bare filename */
    if (strchr(s_m.filename, '/') != NULL || strstr(s_m.filename, "..") != NULL) {
        hal_beep(260, 35);
        return;
    }
    char full[VOS_FS_MAX_PATH];
    modal_join_path(s_m.cwd, s_m.filename, full, sizeof(full));

    modal_path_cb_t cb = s_m.path_cb;
    void *ctx = s_m.ctx;

    vos_fs_stat_t st;
    if (vos_fs_is_mounted() && vos_fs_stat(full, &st) == VOS_FS_OK && !st.is_dir) {
        /* Prompt before overwriting an existing file */
        char msg[96];
        snprintf(msg, sizeof(msg), "Overwrite %.24s?", s_m.filename);
        modal_confirm("File Exists", msg, "Overwrite", overwrite_confirm_cb, NULL);
        snprintf(s_m.pending_save_path, sizeof(s_m.pending_save_path), "%s", full);
        s_m.pending_save_cb = cb;
        s_m.pending_save_ctx = ctx;
        return;
    }

    s_m.kind = MODAL_NONE;
    wm_mark_dirty();
    hal_beep(1175, 20);
    if (cb) cb(full, ctx);
}

static void try_activate_browser_item(void) {
    if (s_m.count <= 0 || s_m.selected < 0 || s_m.selected >= s_m.count) return;
    const vos_fs_dirent_t *e = &s_m.entries[s_m.selected];
    char target[VOS_FS_MAX_PATH];
    modal_join_path(s_m.cwd, e->name, target, sizeof(target));

    if (e->is_dir) {
        snprintf(s_m.cwd, sizeof(s_m.cwd), "%s", target);
        modal_refresh_dir();
        hal_beep(920, 15);
        return;
    }

    if (s_m.kind == MODAL_OPEN) {
        modal_path_cb_t cb = s_m.path_cb;
        void *ctx = s_m.ctx;
        s_m.kind = MODAL_NONE;
        wm_mark_dirty();
        hal_beep(1175, 20);
        if (cb) cb(target, ctx);
    } else if (s_m.kind == MODAL_SAVE) {
        snprintf(s_m.filename, sizeof(s_m.filename), "%s", e->name);
        s_m.filename_len = strlen(s_m.filename);
        s_m.focus_filename = true;
        hal_beep(880, 15);
    }
}

static void get_modal_rect(int16_t *mx, int16_t *my, int16_t *mw, int16_t *mh) {
    if (s_m.kind == MODAL_CONFIRM) {
        *mw = 240;
        *mh = 98;
    } else {
        *mw = 256;
        *mh = 220;
    }
    *mx = (int16_t)((VOS_SCREEN_W - *mw) / 2);
    *my = (int16_t)((VOS_SCREEN_H - VOS_TASKBAR_H - *mh) / 2);
}

bool modal_handle_event(const vos_event_t *evt) {
    if (!modal_is_open() || !evt) return false;
    wm_mark_dirty();

    int16_t mx, my, mw, mh;
    get_modal_rect(&mx, &my, &mw, &mh);

    if (s_m.kind == MODAL_CONFIRM) {
        if (evt->type == VOS_EVT_KEY_DOWN) {
            if (evt->key == VOS_KEY_ESC || evt->key == 'n' || evt->key == 'N') {
                finish_confirm(false);
            } else if (evt->key == 'y' || evt->key == 'Y') {
                finish_confirm(true);
            } else if (evt->key == VOS_KEY_LEFT || evt->key == VOS_KEY_RIGHT || evt->key == VOS_KEY_TAB) {
                s_m.btn_focus = 1 - s_m.btn_focus;
            } else if (evt->key == VOS_KEY_ENTER) {
                finish_confirm(s_m.btn_focus == 0);
            }
            return true;
        }
        if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
            vos_rect_t r_ok  = { (int16_t)(mx + mw - 166), (int16_t)(my + mh - 26), 78, 18 };
            vos_rect_t r_can = { (int16_t)(mx + mw - 82),  (int16_t)(my + mh - 26), 72, 18 };
            vos_rect_t r_x   = { (int16_t)(mx + mw - 16),  (int16_t)(my + 3),       13, 12 };
            if (vos_rect_contains(r_ok, evt->x, evt->y)) {
                finish_confirm(true);
            } else if (vos_rect_contains(r_can, evt->x, evt->y) || vos_rect_contains(r_x, evt->x, evt->y)) {
                finish_confirm(false);
            }
        }
        return true;
    }

    /* MODAL_OPEN or MODAL_SAVE */
    int16_t lx = (int16_t)(mx + 8);
    int16_t ly = (int16_t)(my + 42);
    int16_t lw = (int16_t)(mw - 16);
    int16_t lh = (s_m.kind == MODAL_SAVE) ? 114 : 140;

    if (evt->type == VOS_EVT_MOUSE_WHEEL && s_m.count > 0) {
        int step = evt->wheel > 0 ? -2 : 2;
        s_m.selected += step;
        if (s_m.selected < 0) s_m.selected = 0;
        if (s_m.selected >= s_m.count) s_m.selected = s_m.count - 1;
        return true;
    }

    if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_ESC) {
            modal_close();
            hal_beep(440, 15);
            return true;
        }
        if (s_m.kind == MODAL_SAVE && evt->key == VOS_KEY_TAB) {
            s_m.focus_filename = !s_m.focus_filename;
            return true;
        }

        if (s_m.kind == MODAL_SAVE && s_m.focus_filename) {
            if (evt->key == VOS_KEY_ENTER) {
                try_commit_save();
            } else if (evt->key == VOS_KEY_BACKSPACE) {
                if (s_m.filename_len > 0) s_m.filename[--s_m.filename_len] = '\0';
            } else if (evt->key == VOS_KEY_UP || evt->key == VOS_KEY_DOWN) {
                s_m.focus_filename = false;
            } else if (evt->key >= 32 && evt->key <= 126 && evt->key != '/') {
                if (s_m.filename_len + 1 < sizeof(s_m.filename)) {
                    s_m.filename[s_m.filename_len++] = (char)evt->key;
                    s_m.filename[s_m.filename_len] = '\0';
                }
            }
            return true;
        }

        /* List navigation */
        if (evt->key == VOS_KEY_UP && s_m.selected > 0) {
            s_m.selected--;
        } else if (evt->key == VOS_KEY_DOWN && s_m.selected + 1 < s_m.count) {
            s_m.selected++;
        } else if (evt->key == VOS_KEY_BACKSPACE) {
            modal_go_up();
        } else if (evt->key == VOS_KEY_ENTER) {
            try_activate_browser_item();
        }
        return true;
    }

    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        vos_rect_t r_x   = { (int16_t)(mx + mw - 16), (int16_t)(my + 3), 13, 12 };
        vos_rect_t r_up  = { (int16_t)(mx + 8),       (int16_t)(my + 22), 34, 16 };
        vos_rect_t r_ok  = { (int16_t)(mx + mw - 134),(int16_t)(my + mh - 24), 60, 17 };
        vos_rect_t r_can = { (int16_t)(mx + mw - 68), (int16_t)(my + mh - 24), 60, 17 };

        if (vos_rect_contains(r_x, evt->x, evt->y) || vos_rect_contains(r_can, evt->x, evt->y)) {
            modal_close();
            hal_beep(440, 15);
            return true;
        }
        if (vos_rect_contains(r_up, evt->x, evt->y)) {
            modal_go_up();
            return true;
        }
        if (vos_rect_contains(r_ok, evt->x, evt->y)) {
            if (s_m.kind == MODAL_SAVE) {
                try_commit_save();
            } else {
                try_activate_browser_item();
            }
            return true;
        }
        if (s_m.kind == MODAL_SAVE) {
            vos_rect_t r_name = { (int16_t)(mx + 56), (int16_t)(my + mh - 48), (int16_t)(mw - 64), 17 };
            if (vos_rect_contains(r_name, evt->x, evt->y)) {
                s_m.focus_filename = true;
                return true;
            }
        }
        vos_rect_t r_list = { lx, ly, lw, lh };
        if (vos_rect_contains(r_list, evt->x, evt->y) && s_m.count > 0) {
            s_m.focus_filename = false;
            int row = (evt->y - (ly + 2)) / MODAL_ROW_H;
            int idx = s_m.scroll + row;
            if (idx >= 0 && idx < s_m.count) {
                if (idx == s_m.selected) {
                    try_activate_browser_item();
                } else {
                    s_m.selected = idx;
                    if (s_m.kind == MODAL_SAVE && !s_m.entries[idx].is_dir) {
                        snprintf(s_m.filename, sizeof(s_m.filename), "%s", s_m.entries[idx].name);
                        s_m.filename_len = strlen(s_m.filename);
                    }
                }
            }
        }
    }
    return true;
}

void modal_render(const vos_theme_t *th) {
    if (!modal_is_open() || !th) return;

    int16_t mx, my, mw, mh;
    get_modal_rect(&mx, &my, &mw, &mh);

    gfx_reset_clip();
    /* Drop shadow + raised frame */
    gfx_fill_rect((int16_t)(mx + 4), (int16_t)(my + 4), mw, mh, vos_rgb(10, 12, 16));
    gfx_panel_raised(mx, my, mw, mh, th, th->window_bg);

    /* Titlebar */
    gfx_fill_rect((int16_t)(mx + 2), (int16_t)(my + 2), (int16_t)(mw - 4), VOS_TITLEBAR_H, th->title_active);
    gfx_text((int16_t)(mx + 6), (int16_t)(my + 6), s_m.title, th->title_text);
    gfx_button((int16_t)(mx + mw - 16), (int16_t)(my + 3), 13, 12, "X", th, false, false);

    if (s_m.kind == MODAL_CONFIRM) {
        /* Wrap message across 2 lines cleanly (26 chars per line) */
        char line1[28];
        char line2[28];
        line1[0] = '\0';
        line2[0] = '\0';
        size_t len = strlen(s_m.message);
        if (len <= 27) {
            snprintf(line1, sizeof(line1), "%s", s_m.message);
        } else {
            snprintf(line1, sizeof(line1), "%.27s", s_m.message);
            snprintf(line2, sizeof(line2), "%.27s", s_m.message + 27);
        }
        gfx_text((int16_t)(mx + 12), (int16_t)(my + 30), line1, th->text);
        if (line2[0]) {
            gfx_text((int16_t)(mx + 12), (int16_t)(my + 44), line2, th->text);
        }
        gfx_button((int16_t)(mx + mw - 166), (int16_t)(my + mh - 26), 78, 18,
                   s_m.ok_label, th, false, s_m.btn_focus == 0);
        gfx_button((int16_t)(mx + mw - 82),  (int16_t)(my + mh - 26), 72, 18,
                   "Cancel", th, false, s_m.btn_focus == 1);
        return;
    }

    /* Path bar + Up button */
    gfx_button((int16_t)(mx + 8), (int16_t)(my + 22), 34, 16, "Up", th, false, false);
    gfx_panel_sunken((int16_t)(mx + 46), (int16_t)(my + 22), (int16_t)(mw - 54), 16, th, th->field_bg);
    char pbuf[28];
    snprintf(pbuf, sizeof(pbuf), "%.24s", s_m.cwd);
    gfx_text((int16_t)(mx + 50), (int16_t)(my + 26), pbuf, th->field_text);

    /* File list */
    int16_t lx = (int16_t)(mx + 8);
    int16_t ly = (int16_t)(my + 42);
    int16_t lw = (int16_t)(mw - 16);
    int16_t lh = (s_m.kind == MODAL_SAVE) ? 114 : 140;
    gfx_panel_sunken(lx, ly, lw, lh, th, th->field_bg);

    if (!vos_fs_is_mounted()) {
        gfx_text_centered(lx, (int16_t)(ly + 24), lw, 16, "No SD Card Mounted", th->danger);
    } else if (s_m.count == 0) {
        gfx_text_centered(lx, (int16_t)(ly + 24), lw, 16, "(Empty folder)", th->text_dim);
    } else {
        int vis = (lh - 4) / MODAL_ROW_H;
        if (vis < 1) vis = 1;
        if (s_m.selected < s_m.scroll) s_m.scroll = s_m.selected;
        if (s_m.selected >= s_m.scroll + vis) s_m.scroll = s_m.selected - vis + 1;

        for (int i = 0; i < vis && (s_m.scroll + i) < s_m.count; i++) {
            int idx = s_m.scroll + i;
            const vos_fs_dirent_t *e = &s_m.entries[idx];
            int16_t ry = (int16_t)(ly + 2 + i * MODAL_ROW_H);
            bool sel = (idx == s_m.selected) && !(s_m.kind == MODAL_SAVE && s_m.focus_filename);
            if (sel) {
                gfx_fill_rect((int16_t)(lx + 2), ry, (int16_t)(lw - 4), MODAL_ROW_H, th->accent);
            }
            char line[32];
            if (e->is_dir) {
                snprintf(line, sizeof(line), "[D] %.22s", e->name);
            } else {
                snprintf(line, sizeof(line), "    %.22s", e->name);
            }
            gfx_text((int16_t)(lx + 4), (int16_t)(ry + 3), line, sel ? th->title_text : th->field_text);
        }
    }

    if (s_m.kind == MODAL_SAVE) {
        gfx_text((int16_t)(mx + 8), (int16_t)(my + mh - 43), "Name:", th->text);
        int16_t nx = (int16_t)(mx + 56);
        int16_t ny = (int16_t)(my + mh - 48);
        int16_t nw = (int16_t)(mw - 64);
        gfx_panel_sunken(nx, ny, nw, 17, th, th->field_bg);
        char nbuf[24];
        snprintf(nbuf, sizeof(nbuf), "%.21s", s_m.filename);
        gfx_text((int16_t)(nx + 4), (int16_t)(ny + 5), nbuf, th->field_text);
        if (s_m.focus_filename && (((hal_millis() / 450u) & 1u) == 0)) {
            int16_t cx = (int16_t)(nx + 4 + (int)strlen(nbuf) * 8);
            if (cx < nx + nw - 4) gfx_fill_rect(cx, (int16_t)(ny + 4), 2, 9, th->accent);
        }
        gfx_text((int16_t)(mx + 8), (int16_t)(my + mh - 20), "Tab:List", th->text_dim);
    } else {
        gfx_text((int16_t)(mx + 8), (int16_t)(my + mh - 20), "Ent:Open", th->text_dim);
    }

    gfx_button((int16_t)(mx + mw - 134), (int16_t)(my + mh - 24), 60, 17,
               (s_m.kind == MODAL_SAVE) ? "Save" : "Open", th, false, true);
    gfx_button((int16_t)(mx + mw - 68),  (int16_t)(my + mh - 24), 60, 17,
               "Cancel", th, false, false);
}
