#ifndef VOS_VSCRIPT_INTERNAL_H
#define VOS_VSCRIPT_INTERNAL_H

#include "vscript/vscript.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VS_MAX_CODE     16384
#define VS_MAX_CONSTS   1024
#define VS_STACK_MAX    512

typedef enum {
    VS_VAL_NUM = 0,
    VS_VAL_STR,
    VS_VAL_WIDGET
} vs_val_kind_t;

typedef struct {
    vs_val_kind_t kind;
    union {
        double num;
        const char *str; /* NUL-terminated string living inside VM arena */
        int widget_id;   /* Index into vm->widgets[] */
    } as;
} vs_val_t;

typedef enum {
    VS_PROP_TEXT = 0,
    VS_PROP_X,
    VS_PROP_Y,
    VS_PROP_W,
    VS_PROP_H,
    VS_PROP_VISIBLE,
    VS_PROP_COLOR,
    VS_PROP_BG
} vs_prop_t;

typedef enum {
    VS_EV_CLICK = 0,
    VS_EV_TIMER,
    VS_EV_MDOWN,
    VS_EV_MUP,
    VS_EV_MMOVE
} vs_ev_kind_t;

typedef enum {
    /* Stack & constants */
    OP_CONST = 0,       /* arg = const_idx */
    OP_POP,
    /* Variables */
    OP_GET_GLOBAL,      /* arg = global_slot */
    OP_SET_GLOBAL,      /* arg = global_slot */
    OP_GET_LOCAL,       /* arg = local_slot */
    OP_SET_LOCAL,       /* arg = local_slot */
    /* Arithmetic & logic */
    OP_NEG,
    OP_ADD,
    OP_SUB,
    OP_MUL,
    OP_DIV,
    OP_MOD,
    OP_EQ,
    OP_NE,
    OP_LT,
    OP_GT,
    OP_LE,
    OP_GE,
    OP_NOT,
    OP_TO_BOOL,
    /* Control flow */
    OP_JMP,             /* arg = target_ip */
    OP_JMP_FALSE,       /* pops cond; jumps if falsy */
    OP_JMP_FALSE_PEEK,  /* peeks cond; jumps if falsy (for short-circuit and) */
    OP_JMP_TRUE_PEEK,   /* peeks cond; jumps if truthy (for short-circuit or) */
    /* Calls & functions */
    OP_CALL_USER,       /* arg = (func_idx << 8) | argc */
    OP_CALL_BUILTIN,    /* arg = (builtin_id << 8) | argc */
    OP_RETURN,          /* returns top of stack */
    /* Statements */
    OP_PRINT,           /* arg = argc */
    OP_CLEAR,
    OP_APP,
    OP_WINDOW,
    OP_WAIT,
    OP_QUIT,
    OP_HALT,            /* End of top-level or event handler */
    /* Widgets & properties */
    OP_MAKE_WIDGET,     /* arg = (kind << 16) | (mask << 8) | global_slot; stack has clause values in bit order */
    OP_GET_PROP,        /* arg = prop_id */
    OP_SET_PROP,        /* arg = prop_id (stack: target, value) */
    /* For loop check: stack has [to, step] on top (left on stack until loop end) */
    OP_FOR_INIT,        /* arg = (is_local << 15) | slot; pops from; checks initial condition, jumps via next OP_JMP_FALSE */
    OP_FOR_STEP         /* arg = (is_local << 15) | slot; advances var by step, pushes continue-bool */
} vs_op_t;

/* Widget clause bitmask for OP_MAKE_WIDGET (pushed on stack in bit order 0..6) */
enum {
    VS_WBIT_X     = 1u << 0,
    VS_WBIT_Y     = 1u << 1,
    VS_WBIT_W     = 1u << 2,
    VS_WBIT_H     = 1u << 3,
    VS_WBIT_TEXT  = 1u << 4,
    VS_WBIT_COLOR = 1u << 5,
    VS_WBIT_BG    = 1u << 6
};

typedef enum {
    /* Math & Random (12) */
    BI_INT = 0, BI_ROUND, BI_FLOOR, BI_ABS, BI_SQRT, BI_POW,
    BI_SIN, BI_COS, BI_MIN, BI_MAX, BI_RND, BI_RANDOM,
    /* Text & Conversion (9) */
    BI_STR, BI_NUM, BI_LEN, BI_UPPER, BI_LOWER, BI_MID, BI_FIND, BI_CHR, BI_ASC,
    /* System, Color & Mouse (5) */
    BI_TIME, BI_RGB, BI_MOUSEX, BI_MOUSEY, BI_MOUSEDOWN,
    /* Canvas Drawing (9) */
    BI_CLS, BI_PIXEL, BI_LINE, BI_RECT, BI_FILLRECT, BI_CIRCLE, BI_FILLCIRCLE, BI_DRAWTEXT, BI_GETPIXEL,
    BI_COUNT
} vs_builtin_id_t;

typedef struct {
    uint8_t op;
    uint16_t line;
    int32_t arg;
} vs_instr_t;

typedef struct {
    char name[VS_NAME_MAX];
    int entry_ip;
    int param_count;
    int local_count;
    bool defined;
} vs_func_t;

typedef struct {
    vs_ev_kind_t kind;
    int entry_ip;
    int target_global;      /* for VS_EV_CLICK */
    int timer_expr_ip;      /* for VS_EV_TIMER: bytecode evaluating period_ms, ending in OP_HALT */
    uint32_t period_ms;
    uint32_t next_due_ms;
} vs_event_handler_t;

typedef struct {
    int return_ip;
    int base_local;
    int func_idx;
} vs_frame_t;

typedef struct {
    vs_ev_kind_t kind;
    int widget_id;
    int x, y;
} vs_queued_ev_t;

struct vscript_vm {
    /* Arena allocator (owned by caller; vm itself sits at offset 0 of arena) */
    uint8_t *arena;
    size_t arena_size;
    size_t arena_used;
    size_t arena_code_end; /* Reset point if needed */

    uint32_t (*time_ms_fn)(void);
    uint32_t start_ms;
    uint32_t rng_state;

    /* Program & constants */
    vs_instr_t *code;
    int code_len;
    vs_val_t *consts;
    int const_len;

    /* Symbols */
    char global_names[VS_MAX_GLOBALS][VS_NAME_MAX];
    vs_val_t globals[VS_MAX_GLOBALS];
    bool global_set[VS_MAX_GLOBALS];
    int global_count;

    vs_func_t funcs[VS_MAX_FUNCS];
    int func_count;

    vs_event_handler_t handlers[VS_MAX_EVENTS];
    int handler_count;

    /* Execution state */
    vscript_status_t status;
    bool top_level_done;
    bool timers_inited;
    bool stop_req;
    uint32_t wait_until_ms;

    int ip;
    vs_val_t stack[VS_STACK_MAX];
    int sp;
    vs_frame_t frames[VS_MAX_DEPTH];
    int fp;
    vs_val_t locals[VS_MAX_DEPTH * VS_MAX_LOCALS];

    /* Event dispatch state (runs handlers sequentially without re-entrancy) */
    bool in_handler;
    int pending_handler_idx; /* Next handler index to check for current active event */
    vs_queued_ev_t active_ev;
    bool has_active_ev;
    vs_queued_ev_t evq[VS_EVQ_CAP];
    int evq_head;
    int evq_tail;
    int evq_count;
    bool move_queued;

    /* Mouse state */
    int mouse_x;
    int mouse_y;
    bool mouse_down;
    bool sent_down;

    /* Window, console & widgets */
    char title[VS_TITLE_MAX];
    int req_w;
    int req_h;
    bool has_window;
    bool uses_pointer;

    vscript_widget_t widgets[VS_MAX_WIDGETS];
    int widget_count;

    char console[VS_CON_MAX];
    size_t console_len;
    bool console_active;

    /* Error info */
    int error_line;
    char error_msg[128];
};

/* Arena helpers */
void *vs_arena_alloc(vscript_vm_t *vm, size_t bytes);
const char *vs_arena_strdup(vscript_vm_t *vm, const char *s, size_t len);
void vs_set_error(vscript_vm_t *vm, int line, const char *fmt, ...);

/* Compiler entry point */
bool vs_compile(vscript_vm_t *vm, const char *source);

/* Builtin lookup */
int vs_lookup_builtin(const char *name, int *min_args, int *max_args);

/* Value helpers */
bool vs_is_truthy(vs_val_t v);
const char *vs_val_to_str(vscript_vm_t *vm, vs_val_t v);
double vs_round_away(double x);

#endif /* VOS_VSCRIPT_INTERNAL_H */
