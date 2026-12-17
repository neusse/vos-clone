#include "vscript/vscript_internal.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Built-in function table (35 functions, exact arity from docs.html/simulator.html)
 * -------------------------------------------------------------------------- */
typedef struct {
    const char *name;
    vs_builtin_id_t id;
    int min_args;
    int max_args;
} vs_bi_entry_t;

static const vs_bi_entry_t VS_BUILTINS[] = {
    { "int",        BI_INT,        1, 1 },
    { "round",      BI_ROUND,      1, 1 },
    { "floor",      BI_FLOOR,      1, 1 },
    { "abs",        BI_ABS,        1, 1 },
    { "sqrt",       BI_SQRT,       1, 1 },
    { "pow",        BI_POW,        2, 2 },
    { "sin",        BI_SIN,        1, 1 },
    { "cos",        BI_COS,        1, 1 },
    { "min",        BI_MIN,        2, 2 },
    { "max",        BI_MAX,        2, 2 },
    { "rnd",        BI_RND,        2, 2 },
    { "random",     BI_RANDOM,     0, 0 },
    { "str",        BI_STR,        1, 1 },
    { "num",        BI_NUM,        1, 1 },
    { "len",        BI_LEN,        1, 1 },
    { "upper",      BI_UPPER,      1, 1 },
    { "lower",      BI_LOWER,      1, 1 },
    { "mid",        BI_MID,        2, 3 },
    { "find",       BI_FIND,       2, 2 },
    { "chr",        BI_CHR,        1, 1 },
    { "asc",        BI_ASC,        1, 1 },
    { "time",       BI_TIME,       0, 0 },
    { "rgb",        BI_RGB,        3, 3 },
    { "mousex",     BI_MOUSEX,     0, 1 },
    { "mousey",     BI_MOUSEY,     0, 1 },
    { "mousedown",  BI_MOUSEDOWN,  0, 0 },
    { "cls",        BI_CLS,        1, 2 },
    { "pixel",      BI_PIXEL,      3, 4 },
    { "line",       BI_LINE,       5, 7 },
    { "rect",       BI_RECT,       5, 6 },
    { "fillrect",   BI_FILLRECT,   5, 6 },
    { "circle",     BI_CIRCLE,     4, 5 },
    { "fillcircle", BI_FILLCIRCLE, 4, 5 },
    { "drawtext",   BI_DRAWTEXT,   4, 6 },
    { "getpixel",   BI_GETPIXEL,   3, 3 }
};

int vs_lookup_builtin(const char *name, int *min_args, int *max_args) {
    for (size_t i = 0; i < sizeof(VS_BUILTINS) / sizeof(VS_BUILTINS[0]); i++) {
        if (strcmp(VS_BUILTINS[i].name, name) == 0) {
            if (min_args) *min_args = VS_BUILTINS[i].min_args;
            if (max_args) *max_args = VS_BUILTINS[i].max_args;
            return (int)VS_BUILTINS[i].id;
        }
    }
    return -1;
}

/* --------------------------------------------------------------------------
 * Lexer
 * -------------------------------------------------------------------------- */
typedef enum {
    TK_EOF = 0,
    TK_NL,
    TK_NUM,
    TK_STR,
    TK_IDENT,
    TK_KW,
    TK_OP
} vs_tok_kind_t;

typedef struct {
    vs_tok_kind_t kind;
    int line;
    double num;
    const char *text; /* Interned or arena-stored text */
} vs_tok_t;

static const char *const VS_KEYWORDS[] = {
    "app", "window", "var", "print", "if", "elif", "else", "end", "while", "for",
    "to", "step", "func", "return", "break", "continue", "wait", "on", "and", "or",
    "not", "label", "button", "box", "canvas", "clear", "quit", "true", "false", "pi"
};

static bool is_keyword(const char *s) {
    for (size_t i = 0; i < sizeof(VS_KEYWORDS) / sizeof(VS_KEYWORDS[0]); i++) {
        if (strcmp(VS_KEYWORDS[i], s) == 0) return true;
    }
    return false;
}

#define MAX_TOKENS 4096

typedef struct {
    vscript_vm_t *vm;
    vs_tok_t *toks;
    int tok_count;
    int pos;

    /* Current function scope */
    int cur_func; /* -1 = top-level / on handler */
    char local_names[VS_MAX_LOCALS][VS_NAME_MAX];
    int local_count;

    /* Loop nesting for break / continue */
    int loop_depth;
    int break_patches[16][32];
    int break_counts[16];
    int cont_patches[16][32];
    int cont_counts[16];
    int loop_for_cleanup[16]; /* 2 if inside for-loop (needs 2 POPs on break), 0 for while */

    /* Pending calls to hoisted user functions */
    struct {
        int code_idx;
        char name[VS_NAME_MAX];
        int argc;
        int line;
    } pending_calls[256];
    int pending_count;

    bool failed;
} vs_parser_t;

static bool lex_source(vs_parser_t *p, const char *src) {
    int line = 1;
    const char *s = src;
    p->tok_count = 0;

    while (*s) {
        if (*s == ' ' || *s == '\t' || *s == '\r') {
            s++;
            continue;
        }
        if (*s == '#') {
            while (*s && *s != '\n') s++;
            continue;
        }
        if (*s == '\n') {
            if (p->tok_count > 0 && p->toks[p->tok_count - 1].kind != TK_NL) {
                if (p->tok_count >= MAX_TOKENS) {
                    vs_set_error(p->vm, line, "program is too large");
                    return false;
                }
                p->toks[p->tok_count++] = (vs_tok_t){ TK_NL, line, 0.0, "\n" };
            }
            line++;
            s++;
            continue;
        }

        if (p->tok_count >= MAX_TOKENS - 1) {
            vs_set_error(p->vm, line, "program is too large");
            return false;
        }

        /* String literal */
        if (*s == '"') {
            s++;
            char buf[512];
            size_t len = 0;
            bool closed = false;
            while (*s && *s != '\n') {
                if (*s == '"') {
                    s++;
                    closed = true;
                    break;
                }
                char c = *s++;
                if (c == '\\' && *s && *s != '\n') {
                    char e = *s++;
                    if (e == 'n') c = '\n';
                    else if (e == 't') c = '\t';
                    else c = e;
                }
                if (len + 1 < sizeof(buf)) {
                    buf[len++] = c;
                }
            }
            if (!closed) {
                vs_set_error(p->vm, line, "a text without its closing \"");
                return false;
            }
            buf[len] = '\0';
            const char *interned = vs_arena_strdup(p->vm, buf, len);
            if (!interned) return false;
            p->toks[p->tok_count++] = (vs_tok_t){ TK_STR, line, 0.0, interned };
            continue;
        }

        /* Hex or decimal number */
        if (isdigit((unsigned char)*s) || (*s == '.' && isdigit((unsigned char)s[1]))) {
            double val = 0.0;
            if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
                s += 2;
                unsigned long long hx = 0;
                while (isxdigit((unsigned char)*s)) {
                    hx *= 16u;
                    if (*s >= '0' && *s <= '9') hx += (unsigned)(*s - '0');
                    else if (*s >= 'a' && *s <= 'f') hx += (unsigned)(*s - 'a' + 10);
                    else hx += (unsigned)(*s - 'A' + 10);
                    s++;
                }
                val = (double)hx;
            } else {
                char *endp = NULL;
                val = strtod(s, &endp);
                s = endp;
            }
            if (isalpha((unsigned char)*s) || *s == '_') {
                vs_set_error(p->vm, line, "bad number");
                return false;
            }
            p->toks[p->tok_count++] = (vs_tok_t){ TK_NUM, line, val, "" };
            continue;
        }

        /* Identifier or keyword */
        if (isalpha((unsigned char)*s) || *s == '_') {
            const char *start = s;
            while (isalnum((unsigned char)*s) || *s == '_') s++;
            size_t len = (size_t)(s - start);
            if (len >= VS_NAME_MAX) {
                vs_set_error(p->vm, line, "the name is too long (23 letters at most)");
                return false;
            }
            const char *txt = vs_arena_strdup(p->vm, start, len);
            if (!txt) return false;
            vs_tok_kind_t k = is_keyword(txt) ? TK_KW : TK_IDENT;
            p->toks[p->tok_count++] = (vs_tok_t){ k, line, 0.0, txt };
            continue;
        }

        /* Two-char operators */
        if ((s[0] == '=' && s[1] == '=') ||
            (s[0] == '!' && s[1] == '=') ||
            (s[0] == '<' && s[1] == '=') ||
            (s[0] == '>' && s[1] == '=') ||
            (s[0] == '<' && s[1] == '>')) {
            const char *op = vs_arena_strdup(p->vm, s, 2);
            if (!op) return false;
            p->toks[p->tok_count++] = (vs_tok_t){ TK_OP, line, 0.0, op };
            s += 2;
            continue;
        }

        /* Single-char operators */
        if (strchr("+-*/%(),.=<>[] :", *s) && *s != ' ') {
            const char *op = vs_arena_strdup(p->vm, s, 1);
            if (!op) return false;
            p->toks[p->tok_count++] = (vs_tok_t){ TK_OP, line, 0.0, op };
            s++;
            continue;
        }

        vs_set_error(p->vm, line, "the sign '%c' means nothing here", *s);
        return false;
    }

    p->toks[p->tok_count++] = (vs_tok_t){ TK_EOF, line, 0.0, "" };
    return true;
}

/* --------------------------------------------------------------------------
 * Parser / Emitter helpers
 * -------------------------------------------------------------------------- */
static vs_tok_t *peek(vs_parser_t *p) { return &p->toks[p->pos]; }
static vs_tok_t *peek_n(vs_parser_t *p, int off) {
    int idx = p->pos + off;
    if (idx >= p->tok_count) idx = p->tok_count - 1;
    return &p->toks[idx];
}
static vs_tok_t *advance(vs_parser_t *p) {
    vs_tok_t *t = &p->toks[p->pos];
    if (t->kind != TK_EOF) p->pos++;
    return t;
}

static bool check_kw(vs_parser_t *p, const char *kw) {
    vs_tok_t *t = peek(p);
    return t->kind == TK_KW && strcmp(t->text, kw) == 0;
}

static bool check_ident_txt(vs_parser_t *p, const char *txt) {
    vs_tok_t *t = peek(p);
    return t->kind == TK_IDENT && strcmp(t->text, txt) == 0;
}

static bool check_op(vs_parser_t *p, const char *op) {
    vs_tok_t *t = peek(p);
    return t->kind == TK_OP && strcmp(t->text, op) == 0;
}

static bool match_op(vs_parser_t *p, const char *op) {
    if (check_op(p, op)) { advance(p); return true; }
    return false;
}

static bool match_kw(vs_parser_t *p, const char *kw) {
    if (check_kw(p, kw)) { advance(p); return true; }
    return false;
}

static void skip_nls(vs_parser_t *p) {
    while (peek(p)->kind == TK_NL) advance(p);
}

static void fail_at(vs_parser_t *p, int line, const char *msg) {
    if (!p->failed) {
        p->failed = true;
        vs_set_error(p->vm, line, "%s", msg);
    }
}

static int emit(vs_parser_t *p, vs_op_t op, int32_t arg, int line) {
    if (p->failed) return 0;
    if (p->vm->code_len >= VS_MAX_CODE) {
        fail_at(p, line, "program bytecode limit exceeded");
        return 0;
    }
    int idx = p->vm->code_len++;
    p->vm->code[idx].op = (uint8_t)op;
    p->vm->code[idx].line = (uint16_t)line;
    p->vm->code[idx].arg = arg;
    return idx;
}

static int add_const(vs_parser_t *p, vs_val_t v, int line) {
    if (p->vm->const_len >= VS_MAX_CONSTS) {
        fail_at(p, line, "too many constants");
        return 0;
    }
    int idx = p->vm->const_len++;
    p->vm->consts[idx] = v;
    return idx;
}

static int find_global(vs_parser_t *p, const char *name) {
    for (int i = 0; i < p->vm->global_count; i++) {
        if (strcmp(p->vm->global_names[i], name) == 0) return i;
    }
    return -1;
}

static int get_or_add_global(vs_parser_t *p, const char *name, int line) {
    int idx = find_global(p, name);
    if (idx >= 0) return idx;
    if (p->vm->global_count >= VS_MAX_GLOBALS) {
        fail_at(p, line, "too many global variables (256 at most)");
        return 0;
    }
    idx = p->vm->global_count++;
    snprintf(p->vm->global_names[idx], VS_NAME_MAX, "%s", name);
    p->vm->globals[idx] = (vs_val_t){ VS_VAL_NUM, { .num = 0.0 } };
    p->vm->global_set[idx] = false;
    return idx;
}

static int find_local(vs_parser_t *p, const char *name) {
    if (p->cur_func < 0) return -1;
    for (int i = 0; i < p->local_count; i++) {
        if (strcmp(p->local_names[i], name) == 0) return i;
    }
    return -1;
}

static int add_local(vs_parser_t *p, const char *name, int line) {
    int idx = find_local(p, name);
    if (idx >= 0) return idx;
    if (p->local_count >= VS_MAX_LOCALS) {
        fail_at(p, line, "too many local variables in function (32 at most)");
        return 0;
    }
    idx = p->local_count++;
    snprintf(p->local_names[idx], VS_NAME_MAX, "%s", name);
    return idx;
}

static int find_func(vs_parser_t *p, const char *name) {
    for (int i = 0; i < p->vm->func_count; i++) {
        if (strcmp(p->vm->funcs[i].name, name) == 0) return i;
    }
    return -1;
}

static int parse_prop_name(const char *name) {
    if (strcmp(name, "text") == 0)    return VS_PROP_TEXT;
    if (strcmp(name, "x") == 0)       return VS_PROP_X;
    if (strcmp(name, "y") == 0)       return VS_PROP_Y;
    if (strcmp(name, "w") == 0)       return VS_PROP_W;
    if (strcmp(name, "h") == 0)       return VS_PROP_H;
    if (strcmp(name, "visible") == 0) return VS_PROP_VISIBLE;
    if (strcmp(name, "color") == 0)   return VS_PROP_COLOR;
    if (strcmp(name, "bg") == 0)      return VS_PROP_BG;
    return -1;
}

/* Forward declarations */
static void parse_expr(vs_parser_t *p);
static void parse_stmt(vs_parser_t *p);
static void parse_block(vs_parser_t *p, bool allow_elif_else);

/* --------------------------------------------------------------------------
 * Expressions (exact precedence from simulator.html)
 * -------------------------------------------------------------------------- */
static void parse_call_args(vs_parser_t *p, const char *name, int line) {
    advance(p); /* '(' */
    int argc = 0;
    if (!check_op(p, ")")) {
        for (;;) {
            if (argc >= VS_MAX_ARGS) {
                fail_at(p, line, "too many arguments (8 at most)");
                return;
            }
            parse_expr(p);
            argc++;
            if (!match_op(p, ",")) break;
        }
    }
    if (!match_op(p, ")")) {
        fail_at(p, peek(p)->line, "expected ')' after arguments");
        return;
    }

    int min_a = 0, max_a = 0;
    int bi = vs_lookup_builtin(name, &min_a, &max_a);
    if (bi >= 0) {
        if (argc < min_a || argc > max_a) {
            vs_set_error(p->vm, line, "wrong number of arguments to '%s'", name);
            p->failed = true;
            return;
        }
        if (bi == BI_MOUSEX || bi == BI_MOUSEY || bi == BI_MOUSEDOWN) {
            p->vm->uses_pointer = true;
        }
        emit(p, OP_CALL_BUILTIN, (bi << 8) | argc, line);
        return;
    }

    int fi = find_func(p, name);
    if (fi >= 0) {
        if (argc != p->vm->funcs[fi].param_count) {
            vs_set_error(p->vm, line, "'%s' expects %d argument(s)", name, p->vm->funcs[fi].param_count);
            p->failed = true;
            return;
        }
        emit(p, OP_CALL_USER, (fi << 8) | argc, line);
    } else {
        /* Record pending call to resolve after all hoisted funcs are parsed */
        int ci = emit(p, OP_CALL_USER, argc, line);
        if (p->pending_count < 256) {
            p->pending_calls[p->pending_count].code_idx = ci;
            snprintf(p->pending_calls[p->pending_count].name, VS_NAME_MAX, "%s", name);
            p->pending_calls[p->pending_count].argc = argc;
            p->pending_calls[p->pending_count].line = line;
            p->pending_count++;
        }
    }
}

static void parse_primary(vs_parser_t *p) {
    if (p->failed) return;
    vs_tok_t *t = peek(p);

    if (t->kind == TK_NUM) {
        advance(p);
        int ci = add_const(p, (vs_val_t){ VS_VAL_NUM, { .num = t->num } }, t->line);
        emit(p, OP_CONST, ci, t->line);
        return;
    }
    if (t->kind == TK_STR) {
        advance(p);
        int ci = add_const(p, (vs_val_t){ VS_VAL_STR, { .str = t->text } }, t->line);
        emit(p, OP_CONST, ci, t->line);
        return;
    }
    if (match_kw(p, "true")) {
        int ci = add_const(p, (vs_val_t){ VS_VAL_NUM, { .num = 1.0 } }, t->line);
        emit(p, OP_CONST, ci, t->line);
        return;
    }
    if (match_kw(p, "false")) {
        int ci = add_const(p, (vs_val_t){ VS_VAL_NUM, { .num = 0.0 } }, t->line);
        emit(p, OP_CONST, ci, t->line);
        return;
    }
    if (match_kw(p, "pi")) {
        int ci = add_const(p, (vs_val_t){ VS_VAL_NUM, { .num = 3.141592653589793 } }, t->line);
        emit(p, OP_CONST, ci, t->line);
        return;
    }
    if (match_op(p, "(")) {
        parse_expr(p);
        if (!match_op(p, ")")) {
            fail_at(p, peek(p)->line, "expected ')'");
        }
        return;
    }
    if (t->kind == TK_IDENT) {
        advance(p);
        if (check_op(p, "(")) {
            parse_call_args(p, t->text, t->line);
            return;
        }
        int loc = find_local(p, t->text);
        if (loc >= 0) {
            emit(p, OP_GET_LOCAL, loc, t->line);
        } else {
            int g = get_or_add_global(p, t->text, t->line);
            emit(p, OP_GET_GLOBAL, g, t->line);
        }
        return;
    }

    fail_at(p, t->line, "expected an expression");
}

static void parse_postfix(vs_parser_t *p) {
    parse_primary(p);
    while (!p->failed && match_op(p, ".")) {
        vs_tok_t *prop_tok = peek(p);
        if (prop_tok->kind != TK_IDENT) {
            fail_at(p, prop_tok->line, "expected property name after '.'");
            return;
        }
        advance(p);
        int prop = parse_prop_name(prop_tok->text);
        if (prop < 0) {
            vs_set_error(p->vm, prop_tok->line, "unknown property '.%s'", prop_tok->text);
            p->failed = true;
            return;
        }
        emit(p, OP_GET_PROP, prop, prop_tok->line);
    }
}

static void parse_unary(vs_parser_t *p) {
    if (check_op(p, "-")) {
        int line = advance(p)->line;
        parse_unary(p);
        emit(p, OP_NEG, 0, line);
        return;
    }
    parse_postfix(p);
}

static void parse_mul(vs_parser_t *p) {
    parse_unary(p);
    while (!p->failed) {
        int line = peek(p)->line;
        if (match_op(p, "*"))      { parse_unary(p); emit(p, OP_MUL, 0, line); }
        else if (match_op(p, "/")) { parse_unary(p); emit(p, OP_DIV, 0, line); }
        else if (match_op(p, "%")) { parse_unary(p); emit(p, OP_MOD, 0, line); }
        else break;
    }
}

static void parse_add(vs_parser_t *p) {
    parse_mul(p);
    while (!p->failed) {
        int line = peek(p)->line;
        if (match_op(p, "+"))      { parse_mul(p); emit(p, OP_ADD, 0, line); }
        else if (match_op(p, "-")) { parse_mul(p); emit(p, OP_SUB, 0, line); }
        else break;
    }
}

static void parse_cmp(vs_parser_t *p) {
    parse_add(p);
    if (p->failed) return;
    int line = peek(p)->line;
    if (match_op(p, "=") || match_op(p, "=="))       { parse_add(p); emit(p, OP_EQ, 0, line); }
    else if (match_op(p, "!=") || match_op(p, "<>")) { parse_add(p); emit(p, OP_NE, 0, line); }
    else if (match_op(p, "<"))                       { parse_add(p); emit(p, OP_LT, 0, line); }
    else if (match_op(p, ">"))                       { parse_add(p); emit(p, OP_GT, 0, line); }
    else if (match_op(p, "<="))                      { parse_add(p); emit(p, OP_LE, 0, line); }
    else if (match_op(p, ">="))                      { parse_add(p); emit(p, OP_GE, 0, line); }
}

/* Note: exact precedence from simulator.html: `not` binds BELOW comparisons and ABOVE `and` */
static void parse_not(vs_parser_t *p) {
    if (check_kw(p, "not")) {
        int line = advance(p)->line;
        parse_not(p);
        emit(p, OP_NOT, 0, line);
        return;
    }
    parse_cmp(p);
}

static void parse_and(vs_parser_t *p) {
    parse_not(p);
    while (!p->failed && check_kw(p, "and")) {
        int line = advance(p)->line;
        int jmp = emit(p, OP_JMP_FALSE_PEEK, 0, line);
        emit(p, OP_POP, 0, line);
        parse_not(p);
        p->vm->code[jmp].arg = p->vm->code_len;
        emit(p, OP_TO_BOOL, 0, line);
    }
}

static void parse_or(vs_parser_t *p) {
    parse_and(p);
    while (!p->failed && check_kw(p, "or")) {
        int line = advance(p)->line;
        int jmp = emit(p, OP_JMP_TRUE_PEEK, 0, line);
        emit(p, OP_POP, 0, line);
        parse_and(p);
        p->vm->code[jmp].arg = p->vm->code_len;
        emit(p, OP_TO_BOOL, 0, line);
    }
}

static void parse_expr(vs_parser_t *p) {
    parse_or(p);
}

/* --------------------------------------------------------------------------
 * Statements
 * -------------------------------------------------------------------------- */
static void expect_eol(vs_parser_t *p) {
    if (p->failed) return;
    if (peek(p)->kind == TK_NL) {
        advance(p);
    } else if (peek(p)->kind != TK_EOF) {
        fail_at(p, peek(p)->line, "unexpected token at end of line");
    }
}

static void parse_widget_stmt(vs_parser_t *p, vscript_widget_kind_t kind, int line) {
    if (p->cur_func >= 0) {
        fail_at(p, line, "make widgets outside a function");
        return;
    }
    vs_tok_t *name_tok = peek(p);
    if (name_tok->kind != TK_IDENT) {
        fail_at(p, name_tok->line, "expected widget name");
        return;
    }
    advance(p);
    int gslot = get_or_add_global(p, name_tok->text, line);
    if (kind == VS_WIDGET_CANVAS) {
        p->vm->uses_pointer = true;
    }

    /* Parse optional clauses in ANY order; capture token positions and emit in canonical bit order */
    int clause_expr_pos[7] = { -1, -1, -1, -1, -1, -1, -1 };
    uint32_t mask = 0;

    /* Helper: to evaluate clauses in source order while knowing final mask, emit expressions
       directly as we encounter them and remember the order! Even simpler: record bit order in
       an array and emit OP_MAKE_WIDGET with a 7-bit mask? Wait: clauses are at most 7 items,
       so we can parse each clause directly into a temporary local slot OR parse in two quick
       steps over token stream! Token stream is in RAM, so re-scanning tokens is O(1) and clean! */
    int start_pos = p->pos;
    int end_pos = start_pos;
    while (p->toks[end_pos].kind != TK_NL && p->toks[end_pos].kind != TK_EOF) {
        end_pos++;
    }

    /* Quick structural scan over [start_pos, end_pos) to locate each clause's tokens */
    int cur = start_pos;
    while (cur < end_pos) {
        if (p->toks[cur].kind != TK_IDENT) {
            fail_at(p, p->toks[cur].line, "expected widget clause (at, size, text, color, bg)");
            return;
        }
        const char *cl = p->toks[cur].text;
        cur++;
        if (strcmp(cl, "at") == 0) {
            mask |= VS_WBIT_X | VS_WBIT_Y;
            clause_expr_pos[0] = cur;
            int depth = 0;
            while (cur < end_pos && !(depth == 0 && p->toks[cur].kind == TK_OP && strcmp(p->toks[cur].text, ",") == 0)) {
                if (p->toks[cur].kind == TK_OP && strcmp(p->toks[cur].text, "(") == 0) depth++;
                if (p->toks[cur].kind == TK_OP && strcmp(p->toks[cur].text, ")") == 0) depth--;
                cur++;
            }
            if (cur >= end_pos) { fail_at(p, line, "expected ',' in 'at X, Y'"); return; }
            cur++; /* skip ',' */
            clause_expr_pos[1] = cur;
        } else if (strcmp(cl, "size") == 0) {
            mask |= VS_WBIT_W | VS_WBIT_H;
            clause_expr_pos[2] = cur;
            int depth = 0;
            while (cur < end_pos && !(depth == 0 && p->toks[cur].kind == TK_OP && strcmp(p->toks[cur].text, ",") == 0)) {
                if (p->toks[cur].kind == TK_OP && strcmp(p->toks[cur].text, "(") == 0) depth++;
                if (p->toks[cur].kind == TK_OP && strcmp(p->toks[cur].text, ")") == 0) depth--;
                cur++;
            }
            if (cur >= end_pos) { fail_at(p, line, "expected ',' in 'size W, H'"); return; }
            cur++;
            clause_expr_pos[3] = cur;
        } else if (strcmp(cl, "text") == 0) {
            mask |= VS_WBIT_TEXT;
            clause_expr_pos[4] = cur;
        } else if (strcmp(cl, "color") == 0) {
            mask |= VS_WBIT_COLOR;
            clause_expr_pos[5] = cur;
        } else if (strcmp(cl, "bg") == 0) {
            mask |= VS_WBIT_BG;
            clause_expr_pos[6] = cur;
        } else {
            vs_set_error(p->vm, p->toks[cur - 1].line, "unknown widget option '%s'", cl);
            p->failed = true;
            return;
        }

        /* Skip expression tokens until next top-level clause keyword or end of line */
        int depth = 0;
        while (cur < end_pos) {
            if (p->toks[cur].kind == TK_OP && strcmp(p->toks[cur].text, "(") == 0) depth++;
            else if (p->toks[cur].kind == TK_OP && strcmp(p->toks[cur].text, ")") == 0) depth--;
            else if (depth == 0 && p->toks[cur].kind == TK_IDENT) {
                const char *w = p->toks[cur].text;
                if (strcmp(w, "at") == 0 || strcmp(w, "size") == 0 ||
                    strcmp(w, "text") == 0 || strcmp(w, "color") == 0 || strcmp(w, "bg") == 0) {
                    /* Ensure it's not preceded by binary operator or '.' */
                    if (cur > start_pos) {
                        vs_tok_t *prev = &p->toks[cur - 1];
                        if (prev->kind == TK_OP && (strcmp(prev->text, ".") == 0 ||
                            strcmp(prev->text, "+") == 0 || strcmp(prev->text, "-") == 0 ||
                            strcmp(prev->text, "*") == 0 || strcmp(prev->text, "/") == 0 ||
                            strcmp(prev->text, ",") == 0)) {
                            cur++;
                            continue;
                        }
                    }
                    break;
                }
            }
            cur++;
        }
    }

    if (kind == VS_WIDGET_CANVAS && ((mask & (VS_WBIT_W | VS_WBIT_H)) != (VS_WBIT_W | VS_WBIT_H))) {
        fail_at(p, line, "canvas requires 'size W, H'");
        return;
    }

    /* Emit clause expressions in canonical bit order 0..6 */
    for (int bit = 0; bit < 7; bit++) {
        if (mask & (1u << bit)) {
            p->pos = clause_expr_pos[bit];
            parse_expr(p);
            if (p->failed) return;
        }
    }

    p->pos = end_pos;
    expect_eol(p);

    int32_t arg = ((int32_t)kind << 16) | ((int32_t)mask << 8) | (gslot & 0xFF);
    emit(p, OP_MAKE_WIDGET, arg, line);
}

static void parse_if_stmt(vs_parser_t *p, int line) {
    int end_jmps[32];
    int end_jmp_count = 0;

    for (;;) {
        parse_expr(p);
        expect_eol(p);
        int false_jmp = emit(p, OP_JMP_FALSE, 0, line);
        parse_block(p, true);
        if (p->failed) return;

        if (check_kw(p, "elif")) {
            if (end_jmp_count < 32) end_jmps[end_jmp_count++] = emit(p, OP_JMP, 0, peek(p)->line);
            p->vm->code[false_jmp].arg = p->vm->code_len;
            line = advance(p)->line;
            continue;
        }
        if (check_kw(p, "else")) {
            int eline = advance(p)->line;
            if (match_kw(p, "if")) {
                if (end_jmp_count < 32) end_jmps[end_jmp_count++] = emit(p, OP_JMP, 0, eline);
                p->vm->code[false_jmp].arg = p->vm->code_len;
                line = eline;
                continue;
            }
            expect_eol(p);
            if (end_jmp_count < 32) end_jmps[end_jmp_count++] = emit(p, OP_JMP, 0, eline);
            p->vm->code[false_jmp].arg = p->vm->code_len;
            parse_block(p, false);
            if (p->failed) return;
            if (!match_kw(p, "end")) {
                fail_at(p, peek(p)->line, "expected 'end' to close 'if'");
                return;
            }
            expect_eol(p);
            break;
        }
        if (match_kw(p, "end")) {
            p->vm->code[false_jmp].arg = p->vm->code_len;
            expect_eol(p);
            break;
        }
        fail_at(p, peek(p)->line, "expected 'end' to close 'if'");
        return;
    }

    for (int i = 0; i < end_jmp_count; i++) {
        p->vm->code[end_jmps[i]].arg = p->vm->code_len;
    }
}

static void parse_while_stmt(vs_parser_t *p, int line) {
    if (p->loop_depth >= 16) {
        fail_at(p, line, "loops nested too deeply");
        return;
    }
    int ld = p->loop_depth++;
    p->break_counts[ld] = 0;
    p->cont_counts[ld] = 0;
    p->loop_for_cleanup[ld] = 0;

    int loop_start = p->vm->code_len;
    parse_expr(p);
    expect_eol(p);
    int exit_jmp = emit(p, OP_JMP_FALSE, 0, line);

    parse_block(p, false);
    if (p->failed) return;
    if (!match_kw(p, "end")) {
        fail_at(p, peek(p)->line, "expected 'end' to close 'while'");
        return;
    }
    expect_eol(p);

    emit(p, OP_JMP, loop_start, line);
    int after = p->vm->code_len;
    p->vm->code[exit_jmp].arg = after;

    for (int i = 0; i < p->break_counts[ld]; i++) {
        p->vm->code[p->break_patches[ld][i]].arg = after;
    }
    for (int i = 0; i < p->cont_counts[ld]; i++) {
        p->vm->code[p->cont_patches[ld][i]].arg = loop_start;
    }
    p->loop_depth--;
}

static void parse_for_stmt(vs_parser_t *p, int line) {
    if (p->loop_depth >= 16) {
        fail_at(p, line, "loops nested too deeply");
        return;
    }
    vs_tok_t *vtok = peek(p);
    if (vtok->kind != TK_IDENT) {
        fail_at(p, vtok->line, "expected loop variable name after 'for'");
        return;
    }
    advance(p);
    if (!match_op(p, "=")) {
        fail_at(p, peek(p)->line, "expected '=' in 'for' loop");
        return;
    }

    /* Exact for-variable scoping from simulator.html */
    bool is_local = false;
    int slot = 0;
    if (p->cur_func >= 0) {
        int loc = find_local(p, vtok->text);
        if (loc >= 0) {
            is_local = true;
            slot = loc;
        } else if (find_global(p, vtok->text) >= 0) {
            is_local = false;
            slot = find_global(p, vtok->text);
        } else {
            is_local = true;
            slot = add_local(p, vtok->text, vtok->line);
        }
    } else {
        is_local = false;
        slot = get_or_add_global(p, vtok->text, vtok->line);
    }

    /* Push: from, to, step (default 1.0) -> OP_FOR_INIT stores from, leaves [to, step] on stack and pushes cond */
    parse_expr(p); /* from */
    if (!match_kw(p, "to")) {
        fail_at(p, peek(p)->line, "expected 'to' in 'for' loop");
        return;
    }
    parse_expr(p); /* to */
    if (match_kw(p, "step")) {
        parse_expr(p); /* step */
    } else {
        int ci = add_const(p, (vs_val_t){ VS_VAL_NUM, { .num = 1.0 } }, line);
        emit(p, OP_CONST, ci, line);
    }
    expect_eol(p);

    int32_t slot_arg = ((is_local ? 1 : 0) << 15) | (slot & 0x7FFF);
    emit(p, OP_FOR_INIT, slot_arg, line);
    int init_exit = emit(p, OP_JMP_FALSE, 0, line);

    int ld = p->loop_depth++;
    p->break_counts[ld] = 0;
    p->cont_counts[ld] = 0;
    p->loop_for_cleanup[ld] = 2; /* [to, step] remain on stack during body */

    int body_start = p->vm->code_len;
    parse_block(p, false);
    if (p->failed) return;
    if (!match_kw(p, "end")) {
        fail_at(p, peek(p)->line, "expected 'end' to close 'for'");
        return;
    }
    expect_eol(p);

    int step_ip = p->vm->code_len;
    emit(p, OP_FOR_STEP, slot_arg, line);
    int step_exit = emit(p, OP_JMP_FALSE, 0, line);
    emit(p, OP_JMP, body_start, line);

    int cleanup_ip = p->vm->code_len;
    emit(p, OP_POP, 0, line); /* pop step */
    emit(p, OP_POP, 0, line); /* pop to */

    p->vm->code[init_exit].arg = cleanup_ip;
    p->vm->code[step_exit].arg = cleanup_ip;

    for (int i = 0; i < p->break_counts[ld]; i++) {
        p->vm->code[p->break_patches[ld][i]].arg = cleanup_ip;
    }
    for (int i = 0; i < p->cont_counts[ld]; i++) {
        p->vm->code[p->cont_patches[ld][i]].arg = step_ip;
    }
    p->loop_depth--;
}

static void parse_func_stmt(vs_parser_t *p, int line) {
    if (p->cur_func >= 0 || p->loop_depth > 0) {
        fail_at(p, line, "'func' must be at top level");
        return;
    }
    vs_tok_t *ntok = peek(p);
    if (ntok->kind != TK_IDENT) {
        fail_at(p, ntok->line, "expected function name");
        return;
    }
    advance(p);
    if (vs_lookup_builtin(ntok->text, NULL, NULL) >= 0) {
        fail_at(p, line, "cannot redefine a built-in function");
        return;
    }
    if (find_func(p, ntok->text) >= 0) {
        fail_at(p, line, "duplicate function name");
        return;
    }
    if (p->vm->func_count >= VS_MAX_FUNCS) {
        fail_at(p, line, "too many functions (64 at most)");
        return;
    }

    if (!match_op(p, "(")) {
        fail_at(p, peek(p)->line, "expected '(' after function name");
        return;
    }

    int fi = p->vm->func_count++;
    snprintf(p->vm->funcs[fi].name, VS_NAME_MAX, "%s", ntok->text);
    p->vm->funcs[fi].param_count = 0;
    p->vm->funcs[fi].defined = true;

    p->cur_func = fi;
    p->local_count = 0;

    if (!check_op(p, ")")) {
        for (;;) {
            vs_tok_t *ptok = peek(p);
            if (ptok->kind != TK_IDENT) {
                fail_at(p, ptok->line, "expected parameter name");
                return;
            }
            advance(p);
            if (p->vm->funcs[fi].param_count >= VS_MAX_ARGS) {
                fail_at(p, ptok->line, "too many parameters (8 at most)");
                return;
            }
            add_local(p, ptok->text, ptok->line);
            p->vm->funcs[fi].param_count++;
            if (!match_op(p, ",")) break;
        }
    }
    if (!match_op(p, ")")) {
        fail_at(p, peek(p)->line, "expected ')' after parameters");
        return;
    }
    expect_eol(p);

    /* Jump over function body during top-level execution */
    int skip_jmp = emit(p, OP_JMP, 0, line);
    p->vm->funcs[fi].entry_ip = p->vm->code_len;

    parse_block(p, false);
    if (p->failed) return;
    if (!match_kw(p, "end")) {
        fail_at(p, peek(p)->line, "expected 'end' to close 'func'");
        return;
    }
    expect_eol(p);

    /* Implicit return 0 at end of function */
    int zc = add_const(p, (vs_val_t){ VS_VAL_NUM, { .num = 0.0 } }, line);
    emit(p, OP_CONST, zc, line);
    emit(p, OP_RETURN, 0, line);

    p->vm->funcs[fi].local_count = p->local_count;
    p->vm->code[skip_jmp].arg = p->vm->code_len;
    p->cur_func = -1;
    p->local_count = 0;
}

static void parse_on_stmt(vs_parser_t *p, int line) {
    if (p->cur_func >= 0 || p->loop_depth > 0) {
        fail_at(p, line, "'on' handler must be at top level");
        return;
    }
    if (p->vm->handler_count >= VS_MAX_EVENTS) {
        fail_at(p, line, "too many 'on' handlers (32 at most)");
        return;
    }

    vs_event_handler_t h;
    memset(&h, 0, sizeof(h));
    h.target_global = -1;
    h.timer_expr_ip = -1;

    int skip_jmp = emit(p, OP_JMP, 0, line);

    if (check_ident_txt(p, "click")) {
        advance(p);
        vs_tok_t *wtok = peek(p);
        if (wtok->kind != TK_IDENT) {
            fail_at(p, wtok->line, "expected widget name after 'on click'");
            return;
        }
        advance(p);
        h.kind = VS_EV_CLICK;
        h.target_global = get_or_add_global(p, wtok->text, wtok->line);
    } else if (check_ident_txt(p, "timer")) {
        advance(p);
        h.kind = VS_EV_TIMER;
        h.timer_expr_ip = p->vm->code_len;
        parse_expr(p);
        emit(p, OP_HALT, 0, line);
    } else if (check_ident_txt(p, "mouse")) {
        advance(p);
        p->vm->uses_pointer = true;
        if (check_ident_txt(p, "down"))      { advance(p); h.kind = VS_EV_MDOWN; }
        else if (check_ident_txt(p, "up"))   { advance(p); h.kind = VS_EV_MUP; }
        else if (check_ident_txt(p, "move")) { advance(p); h.kind = VS_EV_MMOVE; }
        else {
            fail_at(p, peek(p)->line, "expected 'down', 'up', or 'move' after 'on mouse'");
            return;
        }
    } else {
        fail_at(p, peek(p)->line, "expected 'click', 'timer', or 'mouse' after 'on'");
        return;
    }

    expect_eol(p);
    h.entry_ip = p->vm->code_len;
    parse_block(p, false);
    if (p->failed) return;
    if (!match_kw(p, "end")) {
        fail_at(p, peek(p)->line, "expected 'end' to close 'on'");
        return;
    }
    expect_eol(p);
    emit(p, OP_HALT, 0, line);

    p->vm->code[skip_jmp].arg = p->vm->code_len;
    p->vm->handlers[p->vm->handler_count++] = h;
}

static void parse_stmt(vs_parser_t *p) {
    if (p->failed) return;
    vs_tok_t *t = peek(p);
    int line = t->line;

    if (match_kw(p, "var")) {
        vs_tok_t *ntok = peek(p);
        if (ntok->kind != TK_IDENT) {
            fail_at(p, ntok->line, "expected variable name after 'var'");
            return;
        }
        advance(p);
        if (match_op(p, "=")) {
            parse_expr(p);
        } else {
            int zc = add_const(p, (vs_val_t){ VS_VAL_NUM, { .num = 0.0 } }, line);
            emit(p, OP_CONST, zc, line);
        }
        expect_eol(p);
        if (p->cur_func >= 0) {
            int loc = add_local(p, ntok->text, line);
            emit(p, OP_SET_LOCAL, loc, line);
        } else {
            int g = get_or_add_global(p, ntok->text, line);
            emit(p, OP_SET_GLOBAL, g, line);
        }
        return;
    }

    if (match_kw(p, "print")) {
        int argc = 0;
        if (peek(p)->kind != TK_NL && peek(p)->kind != TK_EOF) {
            for (;;) {
                if (argc >= 16) {
                    fail_at(p, line, "too many items in 'print' (16 at most)");
                    return;
                }
                parse_expr(p);
                argc++;
                if (!match_op(p, ",")) break;
            }
        }
        expect_eol(p);
        emit(p, OP_PRINT, argc, line);
        return;
    }

    if (match_kw(p, "clear")) { expect_eol(p); emit(p, OP_CLEAR, 0, line); return; }
    if (match_kw(p, "quit"))  { expect_eol(p); emit(p, OP_QUIT, 0, line); return; }

    if (match_kw(p, "app")) {
        parse_expr(p);
        expect_eol(p);
        emit(p, OP_APP, 0, line);
        return;
    }
    if (match_kw(p, "window")) {
        parse_expr(p);
        if (!match_op(p, ",")) {
            fail_at(p, peek(p)->line, "expected ',' in 'window W, H'");
            return;
        }
        parse_expr(p);
        expect_eol(p);
        emit(p, OP_WINDOW, 0, line);
        return;
    }
    if (match_kw(p, "wait")) {
        parse_expr(p);
        expect_eol(p);
        emit(p, OP_WAIT, 0, line);
        return;
    }

    if (match_kw(p, "label"))  { parse_widget_stmt(p, VS_WIDGET_LABEL, line);  return; }
    if (match_kw(p, "button")) { parse_widget_stmt(p, VS_WIDGET_BUTTON, line); return; }
    if (match_kw(p, "box"))    { parse_widget_stmt(p, VS_WIDGET_BOX, line);    return; }
    if (match_kw(p, "canvas")) { parse_widget_stmt(p, VS_WIDGET_CANVAS, line); return; }

    if (match_kw(p, "if"))    { parse_if_stmt(p, line);    return; }
    if (match_kw(p, "while")) { parse_while_stmt(p, line); return; }
    if (match_kw(p, "for"))   { parse_for_stmt(p, line);   return; }
    if (match_kw(p, "func"))  { parse_func_stmt(p, line);  return; }
    if (match_kw(p, "on"))    { parse_on_stmt(p, line);    return; }

    if (match_kw(p, "break")) {
        if (p->loop_depth <= 0) {
            fail_at(p, line, "'break' can only be used inside a loop");
            return;
        }
        expect_eol(p);
        int ld = p->loop_depth - 1;
        int j = emit(p, OP_JMP, 0, line);
        if (p->break_counts[ld] < 32) p->break_patches[ld][p->break_counts[ld]++] = j;
        return;
    }
    if (match_kw(p, "continue")) {
        if (p->loop_depth <= 0) {
            fail_at(p, line, "'continue' can only be used inside a loop");
            return;
        }
        expect_eol(p);
        int ld = p->loop_depth - 1;
        int j = emit(p, OP_JMP, 0, line);
        if (p->cont_counts[ld] < 32) p->cont_patches[ld][p->cont_counts[ld]++] = j;
        return;
    }
    if (match_kw(p, "return")) {
        if (p->cur_func < 0) {
            fail_at(p, line, "'return' can only be used inside a function");
            return;
        }
        if (peek(p)->kind != TK_NL && peek(p)->kind != TK_EOF) {
            parse_expr(p);
        } else {
            int zc = add_const(p, (vs_val_t){ VS_VAL_NUM, { .num = 0.0 } }, line);
            emit(p, OP_CONST, zc, line);
        }
        expect_eol(p);
        emit(p, OP_RETURN, 0, line);
        return;
    }

    /* Identifier-led statements: assignment, property assignment, or standalone call */
    if (t->kind == TK_IDENT) {
        /* 1. Simple variable assignment: NAME = expr */
        if (peek_n(p, 1)->kind == TK_OP && strcmp(peek_n(p, 1)->text, "=") == 0) {
            advance(p); /* NAME */
            advance(p); /* '=' */
            parse_expr(p);
            expect_eol(p);
            int loc = find_local(p, t->text);
            if (loc >= 0) {
                emit(p, OP_SET_LOCAL, loc, line);
            } else {
                int g = get_or_add_global(p, t->text, line);
                emit(p, OP_SET_GLOBAL, g, line);
            }
            return;
        }

        /* 2. Property assignment: NAME.prop = expr */
        if (peek_n(p, 1)->kind == TK_OP && strcmp(peek_n(p, 1)->text, ".") == 0 &&
            peek_n(p, 2)->kind == TK_IDENT &&
            peek_n(p, 3)->kind == TK_OP && strcmp(peek_n(p, 3)->text, "=") == 0) {
            advance(p); /* NAME */
            advance(p); /* '.' */
            vs_tok_t *ptok = advance(p); /* prop */
            advance(p); /* '=' */
            int prop = parse_prop_name(ptok->text);
            if (prop < 0) {
                vs_set_error(p->vm, ptok->line, "unknown property '.%s'", ptok->text);
                p->failed = true;
                return;
            }
            int loc = find_local(p, t->text);
            if (loc >= 0) emit(p, OP_GET_LOCAL, loc, line);
            else emit(p, OP_GET_GLOBAL, get_or_add_global(p, t->text, line), line);
            parse_expr(p);
            expect_eol(p);
            emit(p, OP_SET_PROP, prop, line);
            return;
        }

        /* 3. Standalone function or built-in call */
        if (peek_n(p, 1)->kind == TK_OP && strcmp(peek_n(p, 1)->text, "(") == 0) {
            advance(p);
            parse_call_args(p, t->text, line);
            expect_eol(p);
            emit(p, OP_POP, 0, line);
            return;
        }
    }

    fail_at(p, line, "this line does nothing (a value alone?)");
}

static void parse_block(vs_parser_t *p, bool allow_elif_else) {
    skip_nls(p);
    while (!p->failed && peek(p)->kind != TK_EOF) {
        if (check_kw(p, "end")) break;
        if (allow_elif_else && (check_kw(p, "elif") || check_kw(p, "else"))) break;
        parse_stmt(p);
        skip_nls(p);
    }
}

bool vs_compile(vscript_vm_t *vm, const char *source) {
    vs_parser_t *p = (vs_parser_t *)vs_arena_alloc(vm, sizeof(vs_parser_t));
    if (!p) return false;
    memset(p, 0, sizeof(*p));
    p->vm = vm;
    p->cur_func = -1;

    p->toks = (vs_tok_t *)vs_arena_alloc(vm, sizeof(vs_tok_t) * MAX_TOKENS);
    if (!p->toks) return false;

    if (!lex_source(p, source)) {
        return false;
    }

    skip_nls(p);
    while (!p->failed && peek(p)->kind != TK_EOF) {
        if (check_kw(p, "end") || check_kw(p, "else") || check_kw(p, "elif")) {
            fail_at(p, peek(p)->line, "unexpected block closing keyword at top level");
            return false;
        }
        parse_stmt(p);
        skip_nls(p);
    }

    if (p->failed) return false;
    emit(p, OP_HALT, 0, peek(p)->line);

    /* Resolve hoisted user function calls */
    for (int i = 0; i < p->pending_count; i++) {
        int fi = find_func(p, p->pending_calls[i].name);
        if (fi < 0) {
            vs_set_error(vm, p->pending_calls[i].line, "unknown function '%s'", p->pending_calls[i].name);
            return false;
        }
        if (p->pending_calls[i].argc != vm->funcs[fi].param_count) {
            vs_set_error(vm, p->pending_calls[i].line, "'%s' expects %d argument(s)",
                         p->pending_calls[i].name, vm->funcs[fi].param_count);
            return false;
        }
        vm->code[p->pending_calls[i].code_idx].arg = (fi << 8) | p->pending_calls[i].argc;
    }

    return true;
}
