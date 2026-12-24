#include "apps/apps.h"
#include "core/vos_fs.h"
#include "gui/gfx.h"
#include "gui/modal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILES_MAX_ENTRIES 64
#define FILES_ROW_H       14

typedef struct {
    char cwd[VOS_FS_MAX_PATH];
    vos_fs_dirent_t entries[FILES_MAX_ENTRIES];
    int count;
    int selected;
    int scroll;
    char status[40];
} files_state_t;

static files_state_t s_files;

static int compare_dirent(const void *a, const void *b) {
    const vos_fs_dirent_t *da = (const vos_fs_dirent_t *)a;
    const vos_fs_dirent_t *db = (const vos_fs_dirent_t *)b;
    if (da->is_dir != db->is_dir) {
        return da->is_dir ? -1 : 1;
    }
    return strcmp(da->name, db->name);
}

static void files_refresh(files_state_t *fs) {
    fs->count = 0;
    if (!vos_fs_is_mounted()) {
        snprintf(fs->status, sizeof(fs->status), "No SD Card");
        fs->selected = 0;
        fs->scroll = 0;
        return;
    }

    vos_dir_t *d = NULL;
    vos_fs_err_t err = vos_fs_opendir(fs->cwd, &d);
    if (err != VOS_FS_OK) {
        snprintf(fs->cwd, sizeof(fs->cwd), "/");
        err = vos_fs_opendir(fs->cwd, &d);
        if (err != VOS_FS_OK) {
            snprintf(fs->status, sizeof(fs->status), "Read error");
            return;
        }
    }

    bool has = false;
    vos_fs_dirent_t ent;
    while (fs->count < FILES_MAX_ENTRIES && vos_fs_readdir(d, &ent, &has) == VOS_FS_OK && has) {
        fs->entries[fs->count++] = ent;
    }
    vos_fs_closedir(d);

    if (fs->count > 1) {
        qsort(fs->entries, (size_t)fs->count, sizeof(fs->entries[0]), compare_dirent);
    }
    if (fs->selected >= fs->count) fs->selected = fs->count > 0 ? fs->count - 1 : 0;
    if (fs->selected < 0) fs->selected = 0;
    if (fs->scroll > fs->selected) fs->scroll = fs->selected;

    snprintf(fs->status, sizeof(fs->status), "%d item%s", fs->count, fs->count == 1 ? "" : "s");
}

static void files_join_path(const char *dir, const char *name, char *out, size_t out_size) {
    if (strcmp(dir, "/") == 0) {
        snprintf(out, out_size, "/%s", name);
    } else {
        snprintf(out, out_size, "%s/%s", dir, name);
    }
}

static void files_go_up(files_state_t *fs) {
    if (strcmp(fs->cwd, "/") == 0) return;
    char *slash = strrchr(fs->cwd, '/');
    if (!slash || slash == fs->cwd) {
        snprintf(fs->cwd, sizeof(fs->cwd), "/");
    } else {
        *slash = '\0';
    }
    fs->selected = 0;
    fs->scroll = 0;
    files_refresh(fs);
}

static void files_activate_selected(files_state_t *fs) {
    if (!vos_fs_is_mounted() || fs->count == 0) return;
    vos_fs_dirent_t *e = &fs->entries[fs->selected];
    char target[520];
    files_join_path(fs->cwd, e->name, target, sizeof(target));

    if (e->is_dir) {
        snprintf(fs->cwd, sizeof(fs->cwd), "%s", target);
        fs->selected = 0;
        fs->scroll = 0;
        files_refresh(fs);
        hal_beep(980, 15);
    } else {
        size_t nlen = strlen(e->name);
        if (nlen >= 3 && strcmp(e->name + nlen - 3, ".vs") == 0) {
            app_vscript_open_file(target, true);
            wm_open_app("vscript");
        } else if (nlen >= 3 && strcmp(e->name + nlen - 3, ".sh") == 0) {
            app_sheet_open_file(target);
            wm_open_app("sheet");
        } else if (nlen >= 3 && strcmp(e->name + nlen - 3, ".py") == 0) {
            wm_open_app("terminal");
            app_terminal_run_py(target);
        } else if (nlen >= 2 && strcmp(e->name + nlen - 2, ".c") == 0) {
            wm_open_app("terminal");
            app_terminal_run_c(target);
        } else {
            app_notepad_open_file(target);
            wm_open_app("notepad");
        }
    }
}

static char s_pending_del_path[520];

static void files_delete_confirmed(bool confirmed, void *ctx) {
    files_state_t *fs = (files_state_t *)ctx;
    if (!confirmed || !fs) return;
    if (vos_fs_remove(s_pending_del_path) == VOS_FS_OK) {
        hal_beep(520, 20);
        files_refresh(fs);
    } else {
        snprintf(fs->status, sizeof(fs->status), "Delete failed");
        hal_beep(260, 40);
    }
}

static void files_delete_selected(files_state_t *fs) {
    if (!vos_fs_is_mounted() || fs->count == 0) return;
    vos_fs_dirent_t *e = &fs->entries[fs->selected];
    files_join_path(fs->cwd, e->name, s_pending_del_path, sizeof(s_pending_del_path));
    char msg[96];
    snprintf(msg, sizeof(msg), "Delete %.24s?", e->name);
    modal_confirm("Delete", msg, "Delete", files_delete_confirmed, fs);
}

static void files_open(vos_window_t *win) {
    if (s_files.cwd[0] == '\0') {
        snprintf(s_files.cwd, sizeof(s_files.cwd), "/");
    }
    files_refresh(&s_files);
    win->user_data = &s_files;
}

static void files_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    files_state_t *fs = (files_state_t *)win->user_data;

    /* Toolbar row */
    gfx_button((int16_t)(cx + 4), (int16_t)(cy + 3), 30, 16, "Up", th, false, false);
    gfx_button((int16_t)(cx + 38), (int16_t)(cy + 3), 42, 16, "Open", th, false, false);
    gfx_button((int16_t)(cx + 84), (int16_t)(cy + 3), 36, 16, "Del", th, false, false);
    gfx_button((int16_t)(cx + cw - 42), (int16_t)(cy + 3), 38, 16, "Ref", th, false, false);

    /* Path bar */
    gfx_panel_sunken((int16_t)(cx + 4), (int16_t)(cy + 22), (int16_t)(cw - 8), 15, th, th->field_bg);
    char pbuf[32];
    snprintf(pbuf, sizeof(pbuf), "%.28s", fs->cwd);
    gfx_text((int16_t)(cx + 8), (int16_t)(cy + 26), pbuf, th->field_text);

    /* File list box */
    int16_t lx = (int16_t)(cx + 4);
    int16_t ly = (int16_t)(cy + 40);
    int16_t lw = (int16_t)(cw - 8);
    int16_t lh = (int16_t)(ch - 56);
    gfx_panel_sunken(lx, ly, lw, lh, th, th->field_bg);

    if (!vos_fs_is_mounted()) {
        gfx_text_centered(lx, (int16_t)(ly + 24), lw, 16, "No SD Card Mounted", th->danger);
        gfx_text_centered(lx, (int16_t)(ly + 42), lw, 16, "Insert card & click Ref", th->text_dim);
    } else if (fs->count == 0) {
        gfx_text_centered(lx, (int16_t)(ly + 24), lw, 16, "(Empty folder)", th->text_dim);
    } else {
        int vis_rows = (lh - 4) / FILES_ROW_H;
        if (vis_rows < 1) vis_rows = 1;
        if (fs->selected < fs->scroll) fs->scroll = fs->selected;
        if (fs->selected >= fs->scroll + vis_rows) fs->scroll = fs->selected - vis_rows + 1;

        for (int i = 0; i < vis_rows && (fs->scroll + i) < fs->count; i++) {
            int idx = fs->scroll + i;
            const vos_fs_dirent_t *e = &fs->entries[idx];
            int16_t ry = (int16_t)(ly + 2 + i * FILES_ROW_H);
            bool sel = (idx == fs->selected);
            if (sel) {
                gfx_fill_rect((int16_t)(lx + 2), ry, (int16_t)(lw - 4), FILES_ROW_H, th->accent);
            }
            vos_color_t fg = sel ? th->title_text : th->field_text;
            char line[40];
            if (e->is_dir) {
                snprintf(line, sizeof(line), "[D] %.19s", e->name);
            } else if (e->size >= 1024u) {
                snprintf(line, sizeof(line), "    %-15.15s %uK", e->name, (unsigned)(e->size / 1024u));
            } else {
                snprintf(line, sizeof(line), "    %-15.15s %uB", e->name, (unsigned)e->size);
            }
            gfx_text((int16_t)(lx + 4), (int16_t)(ry + 3), line, fg);
        }
    }

    /* Footer status */
    gfx_text((int16_t)(cx + 6), (int16_t)(cy + ch - 12), fs->status, th->text_dim);
}

static void files_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    files_state_t *fs = (files_state_t *)win->user_data;

    if (evt->type == VOS_EVT_MOUSE_WHEEL && fs->count > 0) {
        int step = evt->wheel > 0 ? -2 : 2;
        fs->selected += step;
        if (fs->selected < 0) fs->selected = 0;
        if (fs->selected >= fs->count) fs->selected = fs->count - 1;
        return;
    }

    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        vos_rect_t r_up   = { (int16_t)(cx + 4), (int16_t)(cy + 3), 30, 16 };
        vos_rect_t r_open = { (int16_t)(cx + 38), (int16_t)(cy + 3), 42, 16 };
        vos_rect_t r_del  = { (int16_t)(cx + 84), (int16_t)(cy + 3), 36, 16 };
        vos_rect_t r_ref  = { (int16_t)(cx + cw - 42), (int16_t)(cy + 3), 38, 16 };

        if (vos_rect_contains(r_up, evt->x, evt->y)) {
            files_go_up(fs);
            return;
        }
        if (vos_rect_contains(r_open, evt->x, evt->y)) {
            files_activate_selected(fs);
            return;
        }
        if (vos_rect_contains(r_del, evt->x, evt->y)) {
            files_delete_selected(fs);
            return;
        }
        if (vos_rect_contains(r_ref, evt->x, evt->y)) {
            if (!vos_fs_is_mounted() && vos_fs_mount() == VOS_FS_OK) {
                (void)vos_fs_ensure_layout();
            }
            files_refresh(fs);
            hal_beep(880, 15);
            return;
        }

        int16_t lx = (int16_t)(cx + 4);
        int16_t ly = (int16_t)(cy + 40);
        int16_t lw = (int16_t)(cw - 8);
        int16_t lh = (int16_t)(ch - 56);
        vos_rect_t r_list = { lx, ly, lw, lh };
        if (vos_rect_contains(r_list, evt->x, evt->y) && fs->count > 0) {
            int row = (evt->y - (ly + 2)) / FILES_ROW_H;
            int idx = fs->scroll + row;
            if (idx >= 0 && idx < fs->count) {
                if (idx == fs->selected) {
                    files_activate_selected(fs);
                } else {
                    fs->selected = idx;
                }
            }
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_UP && fs->selected > 0) {
            fs->selected--;
        } else if (evt->key == VOS_KEY_DOWN && fs->selected + 1 < fs->count) {
            fs->selected++;
        } else if (evt->key == VOS_KEY_ENTER) {
            files_activate_selected(fs);
        } else if (evt->key == VOS_KEY_BACKSPACE) {
            files_go_up(fs);
        } else if (evt->key == VOS_KEY_DEL) {
            files_delete_selected(fs);
        } else if (evt->key == 'r' || evt->key == 'R') {
            files_refresh(fs);
        }
    }
}

static const vos_app_desc_t s_files_app = {
    .id          = "files",
    .name        = "Files",
    .short_label = "Files",
    .category    = VOS_CAT_UTILITIES,
    .default_w   = 236,
    .default_h   = 212,
    .on_open     = files_open,
    .on_close    = NULL,
    .on_draw     = files_draw,
    .on_event    = files_event
};

const vos_app_desc_t *app_files_desc(void) {
    return &s_files_app;
}
