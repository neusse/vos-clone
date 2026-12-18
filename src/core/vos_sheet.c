#include "core/vos_sheet.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    EVAL_OK = 0,
    EVAL_ERR_SYNTAX,
    EVAL_ERR_DIV0,
    EVAL_ERR_CYCLE,
    EVAL_ERR_REF
} eval_err_t;

typedef struct {
    vos_sheet_t *sheet;
    uint8_t state[VOS_SHEET_ROWS][VOS_SHEET_COLS]; /* 0=unvisited, 1=visiting, 2=done */
    eval_err_t cell_err[VOS_SHEET_ROWS][VOS_SHEET_COLS];
} eval_ctx_t;

typedef struct {
    eval_ctx_t *ctx;
    const char *p;
    eval_err_t err;
} expr_parser_t;

static void eval_cell(eval_ctx_t *ctx, int col, int row);
static double parse_expr(expr_parser_t *ep);

static void skip_ws(expr_parser_t *ep) {
    while (*ep->p == ' ' || *ep->p == '\t') ep->p++;
}

static bool parse_cell_ref(const char **pp, int *out_col, int *out_row) {
    const char *p = *pp;
    if (!isalpha((unsigned char)p[0])) return false;
    int col = toupper((unsigned char)p[0]) - 'A';
    p++;
    if (!isdigit((unsigned char)*p)) return false;
    int row = 0;
    while (isdigit((unsigned char)*p)) {
        row = row * 10 + (*p - '0');
        p++;
    }
    /* Reject if followed by alphanumeric (e.g. function name or bad ref) */
    if (isalnum((unsigned char)*p) || *p == '_') return false;
    *out_col = col;
    *out_row = row - 1;
    *pp = p;
    return true;
}

static bool valid_coord(int col, int row) {
    return col >= 0 && col < VOS_SHEET_COLS && row >= 0 && row < VOS_SHEET_ROWS;
}

static double read_cell_num(eval_ctx_t *ctx, int col, int row, eval_err_t *err, bool *is_num) {
    if (!valid_coord(col, row)) {
        *err = EVAL_ERR_REF;
        return 0.0;
    }
    eval_cell(ctx, col, row);
    if (ctx->cell_err[row][col] != EVAL_OK) {
        *err = ctx->cell_err[row][col];
        return 0.0;
    }
    vos_cell_t *c = &ctx->sheet->cells[row][col];
    if (c->kind == VOS_CELL_NUM) {
        if (is_num) *is_num = true;
        return c->value;
    }
    if (is_num) *is_num = false;
    return 0.0;
}

static double parse_func_call(expr_parser_t *ep, const char *name) {
    enum { FN_SUM, FN_AVG, FN_MIN, FN_MAX, FN_COUNT } fn;
    if (strcmp(name, "SUM") == 0) fn = FN_SUM;
    else if (strcmp(name, "AVG") == 0 || strcmp(name, "AVERAGE") == 0) fn = FN_AVG;
    else if (strcmp(name, "MIN") == 0) fn = FN_MIN;
    else if (strcmp(name, "MAX") == 0) fn = FN_MAX;
    else if (strcmp(name, "COUNT") == 0) fn = FN_COUNT;
    else {
        ep->err = EVAL_ERR_SYNTAX;
        return 0.0;
    }

    ep->p++; /* '(' */
    skip_ws(ep);

    double sum = 0.0;
    double vmin = 0.0, vmax = 0.0;
    int count = 0;

    if (*ep->p != ')') {
        for (;;) {
            skip_ws(ep);
            const char *save = ep->p;
            int c1 = 0, r1 = 0;
            bool is_range = false;

            if (parse_cell_ref(&ep->p, &c1, &r1)) {
                skip_ws(ep);
                if (*ep->p == ':') {
                    ep->p++;
                    skip_ws(ep);
                    int c2 = 0, r2 = 0;
                    if (!parse_cell_ref(&ep->p, &c2, &r2)) {
                        ep->err = EVAL_ERR_SYNTAX;
                        return 0.0;
                    }
                    if (!valid_coord(c1, r1) || !valid_coord(c2, r2)) {
                        ep->err = EVAL_ERR_REF;
                        return 0.0;
                    }
                    is_range = true;
                    int clo = c1 < c2 ? c1 : c2, chi = c1 > c2 ? c1 : c2;
                    int rlo = r1 < r2 ? r1 : r2, rhi = r1 > r2 ? r1 : r2;
                    for (int r = rlo; r <= rhi; r++) {
                        for (int c = clo; c <= chi; c++) {
                            bool is_num = false;
                            double v = read_cell_num(ep->ctx, c, r, &ep->err, &is_num);
                            if (ep->err != EVAL_OK) return 0.0;
                            if (is_num) {
                                sum += v;
                                if (count == 0 || v < vmin) vmin = v;
                                if (count == 0 || v > vmax) vmax = v;
                                count++;
                            }
                        }
                    }
                }
            }

            if (!is_range) {
                ep->p = save;
                double v = parse_expr(ep);
                if (ep->err != EVAL_OK) return 0.0;
                sum += v;
                if (count == 0 || v < vmin) vmin = v;
                if (count == 0 || v > vmax) vmax = v;
                count++;
            }

            skip_ws(ep);
            if (*ep->p == ',') {
                ep->p++;
                continue;
            }
            break;
        }
    }

    skip_ws(ep);
    if (*ep->p != ')') {
        ep->err = EVAL_ERR_SYNTAX;
        return 0.0;
    }
    ep->p++;

    switch (fn) {
        case FN_SUM:   return sum;
        case FN_AVG:   return (count > 0) ? (sum / (double)count) : 0.0;
        case FN_MIN:   return (count > 0) ? vmin : 0.0;
        case FN_MAX:   return (count > 0) ? vmax : 0.0;
        case FN_COUNT: return (double)count;
    }
    return 0.0;
}

static double parse_primary(expr_parser_t *ep) {
    skip_ws(ep);
    if (ep->err != EVAL_OK) return 0.0;

    if (*ep->p == '(') {
        ep->p++;
        double v = parse_expr(ep);
        skip_ws(ep);
        if (*ep->p != ')') {
            ep->err = EVAL_ERR_SYNTAX;
            return 0.0;
        }
        ep->p++;
        return v;
    }

    if (isdigit((unsigned char)*ep->p) || (*ep->p == '.' && isdigit((unsigned char)ep->p[1]))) {
        char *endp = NULL;
        double v = strtod(ep->p, &endp);
        ep->p = endp;
        return v;
    }

    if (isalpha((unsigned char)*ep->p)) {
        /* Try function call first: IDENT( */
        const char *start = ep->p;
        char ident[16];
        size_t len = 0;
        while (isalpha((unsigned char)*ep->p) && len + 1 < sizeof(ident)) {
            ident[len++] = (char)toupper((unsigned char)*ep->p++);
        }
        ident[len] = '\0';
        const char *after_ident = ep->p;
        skip_ws(ep);
        if (*ep->p == '(') {
            return parse_func_call(ep, ident);
        }

        /* Otherwise parse cell reference */
        ep->p = start;
        int col = 0, row = 0;
        if (parse_cell_ref(&ep->p, &col, &row)) {
            return read_cell_num(ep->ctx, col, row, &ep->err, NULL);
        }
        (void)after_ident;
    }

    ep->err = EVAL_ERR_SYNTAX;
    return 0.0;
}

static double parse_unary(expr_parser_t *ep) {
    skip_ws(ep);
    if (*ep->p == '-') { ep->p++; return -parse_unary(ep); }
    if (*ep->p == '+') { ep->p++; return parse_unary(ep); }
    return parse_primary(ep);
}

static double parse_mul(expr_parser_t *ep) {
    double v = parse_unary(ep);
    while (ep->err == EVAL_OK) {
        skip_ws(ep);
        if (*ep->p == '*') {
            ep->p++;
            v *= parse_unary(ep);
        } else if (*ep->p == '/') {
            ep->p++;
            double rhs = parse_unary(ep);
            if (ep->err != EVAL_OK) return 0.0;
            if (rhs == 0.0) { ep->err = EVAL_ERR_DIV0; return 0.0; }
            v /= rhs;
        } else {
            break;
        }
    }
    return v;
}

static double parse_expr(expr_parser_t *ep) {
    double v = parse_mul(ep);
    while (ep->err == EVAL_OK) {
        skip_ws(ep);
        if (*ep->p == '+') {
            ep->p++;
            v += parse_mul(ep);
        } else if (*ep->p == '-') {
            ep->p++;
            v -= parse_mul(ep);
        } else {
            break;
        }
    }
    return v;
}

static void format_num_display(double val, char *out, size_t out_size) {
    if (val == 0.0) val = 0.0;
    if (fabs(val) < 1e12 && floor(val) == val) {
        snprintf(out, out_size, "%.0f", val);
    } else {
        snprintf(out, out_size, "%.6g", val);
    }
}

static void eval_cell(eval_ctx_t *ctx, int col, int row) {
    if (ctx->state[row][col] == 2) return;
    if (ctx->state[row][col] == 1) {
        ctx->cell_err[row][col] = EVAL_ERR_CYCLE;
        vos_cell_t *c = &ctx->sheet->cells[row][col];
        c->kind = VOS_CELL_ERR;
        c->value = 0.0;
        snprintf(c->display, sizeof(c->display), "#CYCLE!");
        return;
    }

    ctx->state[row][col] = 1;
    ctx->cell_err[row][col] = EVAL_OK;
    vos_cell_t *c = &ctx->sheet->cells[row][col];

    const char *raw = c->raw;
    if (raw[0] == '\0') {
        c->kind = VOS_CELL_EMPTY;
        c->value = 0.0;
        c->display[0] = '\0';
    } else if (raw[0] == '=') {
        expr_parser_t ep = { ctx, raw + 1, EVAL_OK };
        double val = parse_expr(&ep);
        skip_ws(&ep);
        if (ep.err == EVAL_OK && *ep.p != '\0') {
            ep.err = EVAL_ERR_SYNTAX;
        }
        ctx->cell_err[row][col] = ep.err;
        if (ep.err == EVAL_OK) {
            c->kind = VOS_CELL_NUM;
            c->value = val;
            format_num_display(val, c->display, sizeof(c->display));
        } else {
            c->kind = VOS_CELL_ERR;
            c->value = 0.0;
            if (ep.err == EVAL_ERR_DIV0)       snprintf(c->display, sizeof(c->display), "#DIV0!");
            else if (ep.err == EVAL_ERR_CYCLE) snprintf(c->display, sizeof(c->display), "#CYCLE!");
            else if (ep.err == EVAL_ERR_REF)   snprintf(c->display, sizeof(c->display), "#REF!");
            else                               snprintf(c->display, sizeof(c->display), "#ERR!");
        }
    } else {
        /* Plain number if entire trimmed string parses as double; otherwise text */
        const char *s = raw;
        while (*s && isspace((unsigned char)*s)) s++;
        char *endp = NULL;
        double val = strtod(s, &endp);
        while (endp && *endp && isspace((unsigned char)*endp)) endp++;
        if (s[0] != '\0' && endp && *endp == '\0') {
            c->kind = VOS_CELL_NUM;
            c->value = val;
            format_num_display(val, c->display, sizeof(c->display));
        } else {
            c->kind = VOS_CELL_TEXT;
            c->value = 0.0;
            snprintf(c->display, sizeof(c->display), "%.23s", raw);
        }
    }

    ctx->state[row][col] = 2;
}

void vos_sheet_init(vos_sheet_t *s) {
    vos_sheet_clear(s);
}

void vos_sheet_clear(vos_sheet_t *s) {
    if (!s) return;
    memset(s, 0, sizeof(*s));
}

void vos_sheet_load_demo(vos_sheet_t *s) {
    vos_sheet_clear(s);
    vos_sheet_set_cell(s, 0, 0, "Item");
    vos_sheet_set_cell(s, 1, 0, "Qty");
    vos_sheet_set_cell(s, 2, 0, "Price");
    vos_sheet_set_cell(s, 3, 0, "Total");

    vos_sheet_set_cell(s, 0, 1, "PicoCalc");
    vos_sheet_set_cell(s, 1, 1, "1");
    vos_sheet_set_cell(s, 2, 1, "75");
    vos_sheet_set_cell(s, 3, 1, "=B2*C2");

    vos_sheet_set_cell(s, 0, 2, "Pico2W+");
    vos_sheet_set_cell(s, 1, 2, "1");
    vos_sheet_set_cell(s, 2, 2, "14");
    vos_sheet_set_cell(s, 3, 2, "=B3*C3");

    vos_sheet_set_cell(s, 0, 3, "18650");
    vos_sheet_set_cell(s, 1, 3, "2");
    vos_sheet_set_cell(s, 2, 3, "6.5");
    vos_sheet_set_cell(s, 3, 3, "=B4*C4");

    vos_sheet_set_cell(s, 0, 5, "SUM");
    vos_sheet_set_cell(s, 3, 5, "=SUM(D2:D4)");
    vos_sheet_set_cell(s, 0, 6, "AVG");
    vos_sheet_set_cell(s, 3, 6, "=AVG(D2:D4)");
}

bool vos_sheet_set_cell(vos_sheet_t *s, int col, int row, const char *raw) {
    if (!s || !valid_coord(col, row)) return false;
    if (!raw) raw = "";
    snprintf(s->cells[row][col].raw, VOS_SHEET_RAW_MAX, "%s", raw);
    vos_sheet_recalc(s);
    return true;
}

const vos_cell_t *vos_sheet_get_cell(const vos_sheet_t *s, int col, int row) {
    if (!s || !valid_coord(col, row)) return NULL;
    return &s->cells[row][col];
}

void vos_sheet_recalc(vos_sheet_t *s) {
    if (!s) return;
    eval_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.sheet = s;
    for (int r = 0; r < VOS_SHEET_ROWS; r++) {
        for (int c = 0; c < VOS_SHEET_COLS; c++) {
            eval_cell(&ctx, c, r);
        }
    }
}

vos_fs_err_t vos_sheet_save(const vos_sheet_t *s, const char *path) {
    if (!s || !path) return VOS_FS_ERR_INVALID_PATH;
    if (!vos_fs_is_mounted()) return VOS_FS_ERR_NO_MEDIA;

    (void)vos_fs_mkdir("/Sheets");

    vos_file_t *f = NULL;
    vos_fs_err_t err = vos_fs_open(path, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f);
    if (err != VOS_FS_OK) return err;

    const char *hdr = "# V OS Sheet v1\n";
    size_t w = 0;
    err = vos_fs_write(f, hdr, strlen(hdr), &w);
    for (int r = 0; err == VOS_FS_OK && r < VOS_SHEET_ROWS; r++) {
        for (int c = 0; err == VOS_FS_OK && c < VOS_SHEET_COLS; c++) {
            const char *raw = s->cells[r][c].raw;
            if (raw[0] == '\0') continue;
            char line[80];
            int n = snprintf(line, sizeof(line), "%c%d=%s\n", (char)('A' + c), r + 1, raw);
            if (n > 0) {
                err = vos_fs_write(f, line, (size_t)n, &w);
            }
        }
    }
    vos_fs_err_t cerr = vos_fs_close(f);
    return (err != VOS_FS_OK) ? err : cerr;
}

vos_fs_err_t vos_sheet_load(vos_sheet_t *s, const char *path) {
    if (!s || !path) return VOS_FS_ERR_INVALID_PATH;
    if (!vos_fs_is_mounted()) return VOS_FS_ERR_NO_MEDIA;

    vos_file_t *f = NULL;
    vos_fs_err_t err = vos_fs_open(path, VOS_FS_READ, &f);
    if (err != VOS_FS_OK) return err;

    static char buf[4096];
    size_t n = 0;
    err = vos_fs_read(f, buf, sizeof(buf) - 1, &n);
    vos_fs_close(f);
    if (err != VOS_FS_OK) return err;
    buf[n] = '\0';

    vos_sheet_clear(s);
    char *p = buf;
    while (*p) {
        char *line = p;
        char *nl = strchr(p, '\n');
        if (nl) { *nl = '\0'; p = nl + 1; }
        else    { p += strlen(p); }

        size_t len = strlen(line);
        if (len > 0 && line[len - 1] == '\r') line[--len] = '\0';
        if (line[0] == '\0' || line[0] == '#') continue;

        const char *ref = line;
        int col = 0, row = 0;
        if (parse_cell_ref(&ref, &col, &row) && *ref == '=' && valid_coord(col, row)) {
            snprintf(s->cells[row][col].raw, VOS_SHEET_RAW_MAX, "%s", ref + 1);
        }
    }

    vos_sheet_recalc(s);
    return VOS_FS_OK;
}
