#ifndef VOS_SHEET_H
#define VOS_SHEET_H

#include "core/vos_fs.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VOS_SHEET_COLS     4
#define VOS_SHEET_ROWS     16
#define VOS_SHEET_RAW_MAX  48
#define VOS_SHEET_DISP_MAX 24

typedef enum {
    VOS_CELL_EMPTY = 0,
    VOS_CELL_NUM,
    VOS_CELL_TEXT,
    VOS_CELL_ERR
} vos_cell_kind_t;

typedef struct {
    char raw[VOS_SHEET_RAW_MAX];
    vos_cell_kind_t kind;
    double value;
    char display[VOS_SHEET_DISP_MAX];
} vos_cell_t;

typedef struct {
    vos_cell_t cells[VOS_SHEET_ROWS][VOS_SHEET_COLS];
} vos_sheet_t;

void vos_sheet_init(vos_sheet_t *s);
void vos_sheet_clear(vos_sheet_t *s);
void vos_sheet_load_demo(vos_sheet_t *s);

/* Cell editing & evaluation */
bool vos_sheet_set_cell(vos_sheet_t *s, int col, int row, const char *raw);
const vos_cell_t *vos_sheet_get_cell(const vos_sheet_t *s, int col, int row);
void vos_sheet_recalc(vos_sheet_t *s);

/* Storage Root .sh persistence (via vos_fs) */
vos_fs_err_t vos_sheet_save(const vos_sheet_t *s, const char *path);
vos_fs_err_t vos_sheet_load(vos_sheet_t *s, const char *path);

#endif /* VOS_SHEET_H */
