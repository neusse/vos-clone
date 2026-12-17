#include "apps/apps.h"
#include "core/vos_sheet.h"
#include "gui/gfx.h"
#include "gui/modal.h"

#include <stdio.h>
#include <string.h>

#define SHEET_ROW_H    15
#define SHEET_HDR_W    24
#define SHEET_COL_W    58

typedef struct {
    vos_sheet_t sheet;
    char path[VOS_FS_MAX_PATH];
    int sel_col;
    int sel_row;
    int scroll_row;
    bool editing;
    char edit_buf[VOS_SHEET_RAW_MAX];
    size_t edit_len;
    char status[32];
} sheet_app_state_t;

static sheet_app_state_t s_sh;
static bool s_sh_inited = false;

static void sheet_sync_edit_from_sel(void) {
    const vos_cell_t *c = vos_sheet_get_cell(&s_sh.sheet, s_sh.sel_col, s_sh.sel_row);
    snprintf(s_sh.edit_buf, sizeof(s_sh.edit_buf), "%s", c ? c->raw : "");
    s_sh.edit_len = strlen(s_sh.edit_buf);
    s_sh.editing = false;
}

static void sheet_commit_edit(void) {
    if (!s_sh.editing) return;
    vos_sheet_set_cell(&s_sh.sheet, s_sh.sel_col, s_sh.sel_row, s_sh.edit_buf);
    s_sh.editing = false;
    s_sh.status[0] = '\0';
}

static void sheet_init_once(void) {
    if (s_sh_inited) return;
    vos_sheet_load_demo(&s_sh.sheet);
    snprintf(s_sh.path, sizeof(s_sh.path), "/Sheets/budget.sh");
    s_sh.sel_col = 3;
    s_sh.sel_row = 5;
    s_sh.scroll_row = 0;
    snprintf(s_sh.status, sizeof(s_sh.status), "Demo loaded");
    sheet_sync_edit_from_sel();
    s_sh_inited = true;
}

void app_sheet_open_file(const char *path) {
    sheet_init_once();
    if (!path || !path[0]) return;
    snprintf(s_sh.path, sizeof(s_sh.path), "%s", path);
    if (vos_sheet_load(&s_sh.sheet, path) == VOS_FS_OK) {
        snprintf(s_sh.status, sizeof(s_sh.status), "Loaded");
    } else {
        vos_sheet_clear(&s_sh.sheet);
        snprintf(s_sh.status, sizeof(s_sh.status), "New sheet");
    }
    s_sh.sel_col = 0;
    s_sh.sel_row = 0;
    s_sh.scroll_row = 0;
    sheet_sync_edit_from_sel();
}

static void sheet_save_now(void) {
    sheet_commit_edit();
    if (vos_sheet_save(&s_sh.sheet, s_sh.path) == VOS_FS_OK) {
        snprintf(s_sh.status, sizeof(s_sh.status), "Saved!");
        hal_beep(1175, 22);
    } else {
        snprintf(s_sh.status, sizeof(s_sh.status), "No SD / Err");
        hal_beep(260, 40);
    }
}

static void sheet_modal_open_cb(const char *path, void *ctx) {
    (void)ctx;
    app_sheet_open_file(path);
}

static void sheet_modal_save_cb(const char *path, void *ctx) {
    (void)ctx;
    if (!path || !path[0]) return;
    snprintf(s_sh.path, sizeof(s_sh.path), "%s", path);
    sheet_save_now();
}

static void sheet_clear_confirmed(bool confirmed, void *ctx) {
    (void)ctx;
    if (!confirmed) return;
    vos_sheet_clear(&s_sh.sheet);
    snprintf(s_sh.status, sizeof(s_sh.status), "Cleared");
    sheet_sync_edit_from_sel();
}

static void sheet_open(vos_window_t *win) {
    sheet_init_once();
    win->user_data = &s_sh;
}

static void sheet_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win;
    /* Toolbar + status */
    gfx_button((int16_t)(cx + 3),   (int16_t)(cy + 2), 38, 15, "Open", th, false, false);
    gfx_button((int16_t)(cx + 43),  (int16_t)(cy + 2), 38, 15, "Save", th, false, false);
    gfx_button((int16_t)(cx + 83),  (int16_t)(cy + 2), 38, 15, "Demo", th, false, false);
    gfx_button((int16_t)(cx + 123), (int16_t)(cy + 2), 30, 15, "Clr",  th, false, false);
    if (s_sh.status[0]) {
        gfx_text((int16_t)(cx + 157), (int16_t)(cy + 6), s_sh.status, th->text_dim);
    }

    /* Formula bar: [A1] [raw/edit text] */
    char ref[8];
    snprintf(ref, sizeof(ref), "%c%d", (char)('A' + s_sh.sel_col), s_sh.sel_row + 1);
    gfx_panel_sunken((int16_t)(cx + 3), (int16_t)(cy + 20), 28, 16, th, th->panel_bg);
    gfx_text_centered((int16_t)(cx + 3), (int16_t)(cy + 20), 28, 16, ref, th->accent);

    int16_t fx = (int16_t)(cx + 33);
    int16_t fw = (int16_t)(cw - 36);
    gfx_panel_sunken(fx, (int16_t)(cy + 20), fw, 16, th, th->field_bg);
    char fdisp[32];
    snprintf(fdisp, sizeof(fdisp), "%.26s", s_sh.edit_buf);
    gfx_text((int16_t)(fx + 4), (int16_t)(cy + 24), fdisp, th->field_text);
    if (s_sh.editing && (((hal_millis() / 450u) & 1u) == 0)) {
        int16_t caret_x = (int16_t)(fx + 4 + (int)strlen(fdisp) * 8);
        if (caret_x < fx + fw - 4) {
            gfx_fill_rect(caret_x, (int16_t)(cy + 24), 2, 8, th->accent);
        }
    }

    /* Grid area */
    int16_t gx = (int16_t)(cx + 3);
    int16_t gy = (int16_t)(cy + 39);
    int16_t col_w = (int16_t)((cw - 6 - SHEET_HDR_W) / VOS_SHEET_COLS);
    if (col_w < 40) col_w = 40;

    /* Column headers A..D */
    gfx_panel_raised(gx, gy, SHEET_HDR_W, SHEET_ROW_H, th, th->panel_bg);
    for (int c = 0; c < VOS_SHEET_COLS; c++) {
        int16_t hx = (int16_t)(gx + SHEET_HDR_W + c * col_w);
        char cl[2] = { (char)('A' + c), '\0' };
        gfx_panel_raised(hx, gy, col_w, SHEET_ROW_H, th, th->panel_bg);
        gfx_text_centered(hx, gy, col_w, SHEET_ROW_H, cl, c == s_sh.sel_col ? th->accent : th->text);
    }

    int vis_rows = (ch - 42 - SHEET_ROW_H) / SHEET_ROW_H;
    if (vis_rows < 1) vis_rows = 1;
    if (s_sh.sel_row < s_sh.scroll_row) s_sh.scroll_row = s_sh.sel_row;
    if (s_sh.sel_row >= s_sh.scroll_row + vis_rows) s_sh.scroll_row = s_sh.sel_row - vis_rows + 1;

    for (int vr = 0; vr < vis_rows && (s_sh.scroll_row + vr) < VOS_SHEET_ROWS; vr++) {
        int r = s_sh.scroll_row + vr;
        int16_t ry = (int16_t)(gy + SHEET_ROW_H + vr * SHEET_ROW_H);

        /* Row header */
        char rl[8];
        snprintf(rl, sizeof(rl), "%d", r + 1);
        gfx_panel_raised(gx, ry, SHEET_HDR_W, SHEET_ROW_H, th, th->panel_bg);
        gfx_text_centered(gx, ry, SHEET_HDR_W, SHEET_ROW_H, rl, r == s_sh.sel_row ? th->accent : th->text);

        /* Cells */
        for (int c = 0; c < VOS_SHEET_COLS; c++) {
            int16_t x = (int16_t)(gx + SHEET_HDR_W + c * col_w);
            bool sel = (c == s_sh.sel_col && r == s_sh.sel_row);
            const vos_cell_t *cell = vos_sheet_get_cell(&s_sh.sheet, c, r);

            gfx_fill_rect(x, ry, col_w, SHEET_ROW_H, sel ? th->accent : th->field_bg);
            gfx_draw_rect(x, ry, col_w, SHEET_ROW_H, th->border_dark);

            if (cell && cell->display[0]) {
                int max_ch = (col_w - 4) / 8;
                if (max_ch < 1) max_ch = 1;
                char txt[16];
                snprintf(txt, sizeof(txt), "%.*s", max_ch > 15 ? 15 : max_ch, cell->display);
                vos_color_t fg = sel ? th->title_text :
                                 (cell->kind == VOS_CELL_ERR ? th->danger : th->field_text);
                int16_t tx = (int16_t)(x + 2);
                if (cell->kind == VOS_CELL_NUM) {
                    int tw = (int)strlen(txt) * 8;
                    tx = (int16_t)(x + col_w - 2 - tw);
                    if (tx < x + 2) tx = (int16_t)(x + 2);
                }
                gfx_text(tx, (int16_t)(ry + 4), txt, fg);
            }
        }
    }
}

static void sheet_move_sel(int dc, int dr) {
    sheet_commit_edit();
    s_sh.sel_col += dc;
    s_sh.sel_row += dr;
    if (s_sh.sel_col < 0) s_sh.sel_col = 0;
    if (s_sh.sel_col >= VOS_SHEET_COLS) s_sh.sel_col = VOS_SHEET_COLS - 1;
    if (s_sh.sel_row < 0) s_sh.sel_row = 0;
    if (s_sh.sel_row >= VOS_SHEET_ROWS) s_sh.sel_row = VOS_SHEET_ROWS - 1;
    sheet_sync_edit_from_sel();
}

static void sheet_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win;
    if (evt->type == VOS_EVT_MOUSE_WHEEL) {
        sheet_move_sel(0, evt->wheel > 0 ? -2 : 2);
        return;
    }
    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        vos_rect_t r_open = { (int16_t)(cx + 3),   (int16_t)(cy + 2), 38, 15 };
        vos_rect_t r_save = { (int16_t)(cx + 43),  (int16_t)(cy + 2), 38, 15 };
        vos_rect_t r_demo = { (int16_t)(cx + 83),  (int16_t)(cy + 2), 38, 15 };
        vos_rect_t r_clr  = { (int16_t)(cx + 123), (int16_t)(cy + 2), 30, 15 };
        if (vos_rect_contains(r_open, evt->x, evt->y)) {
            modal_open_file("Open Sheet", "/Sheets", ".sh", sheet_modal_open_cb, NULL);
            return;
        }
        if (vos_rect_contains(r_save, evt->x, evt->y)) {
            const char *base = strrchr(s_sh.path, '/');
            modal_save_file("Save Sheet", "/Sheets", base ? base + 1 : "sheet.sh", sheet_modal_save_cb, NULL);
            return;
        }
        if (vos_rect_contains(r_demo, evt->x, evt->y)) {
            vos_sheet_load_demo(&s_sh.sheet);
            snprintf(s_sh.status, sizeof(s_sh.status), "Demo loaded");
            sheet_sync_edit_from_sel();
            hal_beep(980, 15);
            return;
        }
        if (vos_rect_contains(r_clr, evt->x, evt->y)) {
            modal_confirm("Clear Sheet", "Clear all cells in sheet?", "Clear", sheet_clear_confirmed, NULL);
            return;
        }

        int16_t gx = (int16_t)(cx + 3 + SHEET_HDR_W);
        int16_t gy = (int16_t)(cy + 39 + SHEET_ROW_H);
        int16_t col_w = (int16_t)((cw - 6 - SHEET_HDR_W) / VOS_SHEET_COLS);
        if (col_w < 40) col_w = 40;
        if (evt->x >= gx && evt->y >= gy && evt->y < cy + ch) {
            int c = (evt->x - gx) / col_w;
            int r = s_sh.scroll_row + (evt->y - gy) / SHEET_ROW_H;
            if (c >= 0 && c < VOS_SHEET_COLS && r >= 0 && r < VOS_SHEET_ROWS) {
                sheet_commit_edit();
                s_sh.sel_col = c;
                s_sh.sel_row = r;
                sheet_sync_edit_from_sel();
            }
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if ((evt->mods & 0x02u) && (evt->key == 'o' || evt->key == 'O')) {
            modal_open_file("Open Sheet", "/Sheets", ".sh", sheet_modal_open_cb, NULL);
            return;
        }
        if ((evt->mods & 0x02u) && (evt->key == 's' || evt->key == 'S')) {
            if (evt->mods & 0x01u) {
                const char *base = strrchr(s_sh.path, '/');
                modal_save_file("Save Sheet", "/Sheets", base ? base + 1 : "sheet.sh", sheet_modal_save_cb, NULL);
            } else {
                sheet_save_now();
            }
            return;
        }
        if (evt->key == VOS_KEY_UP)    { sheet_move_sel(0, -1); return; }
        if (evt->key == VOS_KEY_DOWN)  { sheet_move_sel(0, 1);  return; }
        if (evt->key == VOS_KEY_LEFT && !s_sh.editing)  { sheet_move_sel(-1, 0); return; }
        if (evt->key == VOS_KEY_RIGHT && !s_sh.editing) { sheet_move_sel(1, 0);  return; }
        if (evt->key == VOS_KEY_TAB)   { sheet_move_sel(1, 0);  return; }
        if (evt->key == VOS_KEY_ENTER) {
            sheet_commit_edit();
            sheet_move_sel(0, 1);
            return;
        }
        if (evt->key == VOS_KEY_ESC) {
            sheet_sync_edit_from_sel();
            return;
        }
        if (evt->key == VOS_KEY_DEL) {
            vos_sheet_set_cell(&s_sh.sheet, s_sh.sel_col, s_sh.sel_row, "");
            sheet_sync_edit_from_sel();
            return;
        }
        if (evt->key == VOS_KEY_BACKSPACE) {
            s_sh.editing = true;
            if (s_sh.edit_len > 0) s_sh.edit_buf[--s_sh.edit_len] = '\0';
            return;
        }
        if (evt->key >= 32 && evt->key <= 126) {
            if (!s_sh.editing) {
                s_sh.editing = true;
                s_sh.edit_buf[0] = '\0';
                s_sh.edit_len = 0;
            }
            if (s_sh.edit_len + 1 < VOS_SHEET_RAW_MAX) {
                s_sh.edit_buf[s_sh.edit_len++] = (char)evt->key;
                s_sh.edit_buf[s_sh.edit_len] = '\0';
            }
        }
    }
}

static const vos_app_desc_t s_sheet_app = {
    .id          = "sheet",
    .name        = "Sheet",
    .short_label = "Sheet",
    .category    = VOS_CAT_UTILITIES,
    .default_w   = 268,
    .default_h   = 216,
    .on_open     = sheet_open,
    .on_close    = NULL,
    .on_draw     = sheet_draw,
    .on_event    = sheet_event
};

const vos_app_desc_t *app_sheet_desc(void) {
    return &s_sheet_app;
}
