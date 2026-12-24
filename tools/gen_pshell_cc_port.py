#!/usr/bin/env python3
"""Generate src/cc/vos_cc_arm.c from third_party/pshell_cc/cc.c cleanly and deterministically."""
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "third_party" / "pshell_cc" / "cc.c"
DST = ROOT / "src" / "cc" / "vos_cc_arm.c"

text = SRC.read_text(encoding="utf-8")

def replace_exact(s: str, old: str, new: str, label: str) -> str:
    if old not in s:
        raise SystemExit(f"Anchor not found for {label}: {old[:80]!r}")
    return s.replace(old, new, 1)

def remove_region(s: str, start_anchor: str, end_anchor: str, label: str) -> str:
    i = s.find(start_anchor)
    j = s.find(end_anchor, i if i >= 0 else 0)
    if i < 0 or j <= i:
        raise SystemExit(f"Region anchors not found for {label}: {start_anchor!r} .. {end_anchor!r}")
    return s[:i] + s[j:]

# 1. Replace top includes & hardware headers with V OS adapters
old_includes = """// pico SDK hardware support functions
#include <hardware/adc.h>
#include <hardware/clocks.h>
#include <hardware/gpio.h>
#include <hardware/i2c.h>
#include <hardware/irq.h>
#include <hardware/pwm.h>
#include <hardware/spi.h>
#include <hardware/sync.h>
#include <hardware/uart.h>

// pico SDK functions
#include <pico/rand.h>
#include <pico/stdio.h>
#include <pico/time.h>

// disassembler, compiler, and file system functions
#include "armdisasm.h"
#include "cc.h"
#include "cc_malloc.h"
#include "cc_peep.h"
#include "io.h"
"""

new_includes = """#include <stdlib.h>
#include <hardware/sync.h>
#include <pico/stdlib.h>

#include "cc/vos_cc.h"
#include "cc/vos_cc_io.h"
#include "cc.h"
#include "cc_malloc.h"
#include "cc_peep.h"

/* Route compiler diagnostics & help into V OS Terminal */
#define printf  vos_cc_printf
#define vprintf vos_cc_vprintf
"""
text = replace_exact(text, old_includes, new_includes, "includes")

# 2. Clear UDATA section attribute and disable ANSI bold escapes in pixel terminal
text = replace_exact(text, '#define UDATA __attribute__((section(".ccudata")))', '#define UDATA', "UDATA")
text = replace_exact(text, '#define VT_BOLD "\\033[1m"\n#define VT_NORMAL "\\033[m"',
                     '#define VT_BOLD ""\n#define VT_NORMAL ""', "VT_BOLD")

# 3. Replace __StackLimit & external shims with 32 KB aligned executable SRAM arena
old_externs = """// pshell common functions
extern char* full_path(char* name);                  // expand file name to full path name
extern int cc_printf(void* stk, int wrds, int prnt); // shim for printf and sprintf
extern void get_screen_xy(int* x, int* y);           // retrieve screem dimensions
extern void cc_exit(int rc);                         // C exit function
extern char __StackLimit[];                          // start of code segment"""

new_externs = """extern int cc_printf(void* stk, int wrds, int prnt);
extern int vos_cc_x_printf(int etype);
extern int vos_cc_x_sprintf(int etype);

/* 32 KB executable internal SRAM arena (16 KB Thumb-2 code + 16 KB globals) */
static uint8_t s_cc_arena[TEXT_BYTES + DATA_BYTES] __attribute__((aligned(4)));
#define VOS_CC_ARENA ((char *)s_cc_arena)

static jmp_buf s_exit_jmp;
static int     s_exit_rc = 0;
static const char *s_override_src = NULL;
static bool    s_run_ok = false;

static char s_path_tmp[VOS_FS_MAX_PATH];
static char* full_path(char* name) {
    if (!name || !name[0]) return "/";
    if (vos_fs_normalize_path(name, s_path_tmp, sizeof(s_path_tmp)) != VOS_FS_OK) {
        snprintf(s_path_tmp, sizeof(s_path_tmp), "%s", name);
    }
    return s_path_tmp;
}

static void get_screen_xy(int* x, int* y) {
    if (x) *x = 40;
    if (y) *y = 20;
}

__attribute__((__noreturn__)) static void cc_exit(int rc) {
    s_exit_rc = rc;
    longjmp(s_exit_jmp, 1);
}

/* Self-contained tracked allocator (freed cleanly after every compile/run) */
typedef struct qentry_s {
    struct qentry_s* next;
    char data[0];
} qentry_t;
static qentry_t s_malloc_list;

void* cc_malloc(int l, int cc_flag, int zero) {
    qentry_t* blk = (qentry_t*)malloc((size_t)l + sizeof(qentry_t));
    if (!blk) {
        if (cc_flag) run_fatal("out of memory");
        return 0;
    }
    if (zero && l > 0) memset(blk->data, 0, (size_t)l);
    blk->next = s_malloc_list.next;
    s_malloc_list.next = blk;
    return blk->data;
}

void cc_free(void* ptr, int user) {
    if (!ptr) {
        if (user) run_fatal("freeing a NULL pointer");
        else fatal("freeing a NULL pointer");
    }
    qentry_t* p2 = (qentry_t*)ptr - 1;
    qentry_t* last = &s_malloc_list;
    qentry_t* p3 = s_malloc_list.next;
    while (p3) {
        if (p2 == p3) {
            last->next = p2->next;
            free(p2);
            return;
        }
        last = p3;
        p3 = p3->next;
    }
    if (user) run_fatal("corrupted memory");
    else fatal("corrupted memory");
}

void cc_free_all(void) {
    while (s_malloc_list.next) {
        qentry_t* blk = s_malloc_list.next;
        s_malloc_list.next = blk->next;
        free(blk);
    }
}"""
text = replace_exact(text, old_externs, new_externs, "externs")

# 4. Strip disassembler references cleanly (just like picocalc-cc compiler.cmake)
text = replace_exact(text, "static int src_opt UDATA;             // print source and assembly flag",
                     "enum { src_opt = 0 };", "src_opt")
text = replace_exact(text, "static ARMSTATE state UDATA;          // disassembler state\n", "", "ARMSTATE")
text = remove_region(text, "            if (src_opt && !d->inserted)", "            next();\n            t = 0;\n            b = c = 0;", "disasm1")
text = remove_region(text, "                if (src_opt) {\n                    printf", "                id = sym_base;\n                struct ident_s* id2", "disasm2")
text = remove_region(text, "                    if (src_opt && !dd->inserted)", "                    dd->val = (int)data;", "disasm3")
text = remove_region(text, "            } else if ((*argv)[1] == 's')", "            } else if ((*argv)[1] == 'n')", "disasm_opt")
text = remove_region(text, "        // optionally enable and add known symbols", "        // add SDK and clib symbols", "disasm_init")
text = remove_region(text, "        if (src_opt)\n            disasm_cleanup", "        // entry point main must be declared", "disasm_cleanup")

# 5. Swap cc_defs.h & cc_extrns.h for V OS versions + safe fatal_func line printing
text = replace_exact(text, '#include "cc_defs.h"', '#include "cc/vos_cc_defs.h"', "cc_defs")
text = replace_exact(text, '#include "cc_extrns.h"', '#include "cc/vos_cc_extrns.h"', "cc_extrns")

old_fatal_ln = """    if (lineno > 0) {
        lp = src_base;
        int lno = lineno;
        while (--lno)
            lp = strchr(lp, '\\n') + 1;
        p = strchr(lp, '\\n');
        printf("\\n" VT_BOLD "%d:" VT_NORMAL " %.*s\\n", lineno, p - lp, lp);
    }"""
new_fatal_ln = """    if (lineno > 0 && src_base) {
        lp = src_base;
        int lno = lineno;
        while (--lno && lp) {
            char *nl = strchr(lp, '\\n');
            lp = nl ? (nl + 1) : NULL;
        }
        if (lp) {
            p = strchr(lp, '\\n');
            int len = p ? (int)(p - lp) : (int)strlen(lp);
            printf("\\n%d: %.*s\\n", lineno, len, lp);
        }
    }"""
text = replace_exact(text, old_fatal_ln, new_fatal_ln, "fatal_ln")

# 6. Update includes[] help table to match V OS headers
old_inc_tbl = """static const struct {
    const char* name;
    const struct define_grp* grp;
} includes[] = {{"stdio", stdio_defines}, {"stdlib", stdlib_defines}, {"string", string_defines},
                {"math", math_defines},   {"sync", sync_defines},     {"time", time_defines},
                {"gpio", gpio_defines},   {"pwm", pwm_defines},       {"adc", adc_defines},
                {"clocks", clk_defines},  {"i2c", i2c_defines},       {"spi", spi_defines},
                {"irq", irq_defines},     {"uart", uart_defines},     {0}};"""
new_inc_tbl = """static const struct {
    const char* name;
    const struct define_grp* grp;
} includes[] = {{"vos", vos_defines}, {"stdio", stdio_defines}, {"stdlib", stdlib_defines},
                {"string", string_defines}, {"math", math_defines}, {"time", time_defines}, {0, 0}};"""
text = replace_exact(text, old_inc_tbl, new_inc_tbl, "includes_tbl")

# 7. Wire x_printf/x_sprintf to optimization-safe assembly trampolines
text = replace_exact(text, "static int x_printf(int etype);\nstatic int x_sprintf(int etype);",
                     "#define x_printf  vos_cc_x_printf\n#define x_sprintf vos_cc_x_sprintf", "x_printf_decl")

old_ps = """static int printf_sprintf(int etype, int prntf, int* sp) {
    int stack[ADJ_MASK + ADJ_MASK + 2];
    int stkp = 0;
    int n_parms = (etype & ADJ_MASK);
    etype >>= 10;
    for (int j = n_parms - 1; j >= 0; j--)
        if ((etype & (1 << j)) == 0)
            stack[stkp++] = sp[j];
        else {
            if (stkp & 1)
                stack[stkp++] = 0;
            union {
                double d;
                int ii[2];
            } u;
            u.d = *((float*)&sp[j]);
            stack[stkp++] = u.ii[0];
            stack[stkp++] = u.ii[1];
        }
    int r = cc_printf(stack, stkp, prntf);
    if (prntf)
        fflush(stdout);
    return r;
}

// More shims
static char* x_strdup(char* s) {
    int l = strlen(s);
    char* c = cc_malloc(l + 1, 0, 0);
    if (c)
        strcpy(c, s);
    return c;
}

static int x_printf(int etype) {
    int* sp;
    asm volatile("mov %0, sp \\n" : "=r"(sp));
    sp += 2;
    printf_sprintf(etype, 1, sp);
}

static int x_sprintf(int etype) {
    int* sp;
    asm volatile("mov %0, sp \\n" : "=r"(sp));
    sp += 2;
    printf_sprintf(etype, 0, sp);
}"""

new_ps = """int vos_cc_printf_sprintf(int etype, int prntf, int* sp) {
    int stack[ADJ_MASK + ADJ_MASK + 2];
    int stkp = 0;
    int n_parms = (etype & ADJ_MASK);
    etype >>= 10;
    for (int j = n_parms - 1; j >= 0; j--) {
        if ((etype & (1 << j)) == 0) {
            stack[stkp++] = sp[j];
        } else {
            if (stkp & 1) stack[stkp++] = 0;
            union {
                double d;
                int ii[2];
            } u;
            u.d = *((float*)&sp[j]);
            stack[stkp++] = u.ii[0];
            stack[stkp++] = u.ii[1];
        }
    }
    return cc_printf(stack, stkp, prntf);
}

static char* x_strdup(char* s) {
    int l = (int)strlen(s);
    char* c = cc_malloc(l + 1, 0, 0);
    if (c) strcpy(c, s);
    return c;
}"""
text = replace_exact(text, old_ps, new_ps, "printf_sprintf")

# 8. Replace __ccudata memset with explicit reset function & add V OS defines
old_cc_init = """    // clear uninitialized global variables
    extern char __ccudata_start__, __ccudata_end__;
    memset(&__ccudata_start__, 0, &__ccudata_end__ - &__ccudata_start__);
    extern const char* pshell_version;"""

new_cc_init = """    /* Clear all compiler state between invocations (no custom linker section needed) */
    relocs = NULL; nrelocs = 0; p = NULL; lp = NULL;
    data = NULL; data_base = NULL; base_sp = NULL; le = NULL;
    ecas = NULL; ncas = NULL; def = NULL;
    brks = NULL; cnts = NULL; pcrel = NULL; pcrel_1st = NULL; pcrel_count = 0;
    swtc = 0; brkc = 0; cntc = 0; tsize = NULL; tnew = 0; tk = 0; ty = 0;
    compound = 0; rtf = 0; rtt = 0; loc = 0; lineno = 0;
    nopeep_opt = 0; uchar_opt = 0; n = NULL; ld = 0;
    pplev = 0; pplevt = 0; ast = NULL; ofn = NULL; indef = 0; src_base = NULL;
    id = NULL; sym_base = NULL; members = NULL; file_list = NULL; fd = NULL; fp = NULL;
    s_malloc_list.next = NULL;
    s_run_ok = false;"""
text = replace_exact(text, old_cc_init, new_cc_init, "cc_init")

# Replace __StackLimit with VOS_CC_ARENA everywhere
text = text.replace("__StackLimit", "VOS_CC_ARENA")

# Replace add_defines block
old_add_defs = """        // add SDK and clib symbols
        add_defines(stdio_defines);
        add_defines(gpio_defines);
        add_defines(pwm_defines);
        add_defines(clk_defines);
        add_defines(i2c_defines);
        add_defines(spi_defines);
        add_defines(irq_defines);
        add_defines(uart_defines);"""
new_add_defs = """        // add V OS and clib symbols
        add_defines(stdio_defines);
        add_defines(vos_defines);"""
text = replace_exact(text, old_add_defs, new_add_defs, "add_defines")

# 9. Support s_override_src (in-memory source) alongside file loading
old_load_src = """        // make a copy of the full path and append .c if necessary
        char* fn = cc_malloc(strlen(full_path(*argv)) + 3, 1, 1);
        strcpy(fn, full_path(*argv));
        if (strrchr(fn, '.') == NULL)
            strcat(fn, ".c");
        // allocate a file descriptor and open the input file
        fd = cc_malloc(sizeof(lfs_file_t), 1, 1);
        if (fs_file_open(fd, fn, LFS_O_RDONLY) < LFS_ERR_OK) {
            cc_free(fd, 0);
            fd = NULL;
            fatal("could not open %s \\n", fn);
        }
        // don't need the filename anymore
        cc_free(fn, 0);
        // get the file size
        int fl = fs_file_seek(fd, 0, SEEK_END);
        fs_file_seek(fd, 0, SEEK_SET);
        // allocate the source buffer, terminate it, then close the file
        src_base = p = lp = cc_malloc(fl + 1, 1, 1);
        // move the file contents to the source buffer
        if (fs_file_read(fd, src_base, fl) != fl)
            fatal("error reading source");
        src_base[fl] = 0;
        fs_file_close(fd);
        // free the file descriptor
        cc_free(fd, 0);
        fd = 0;"""

new_load_src = """        if (s_override_src) {
            int fl = (int)strlen(s_override_src);
            src_base = p = lp = cc_malloc(fl + 1, 1, 1);
            memcpy(src_base, s_override_src, (size_t)fl);
            src_base[fl] = 0;
        } else {
            char* fn = cc_malloc((int)strlen(full_path(*argv)) + 3, 1, 1);
            strcpy(fn, full_path(*argv));
            if (strrchr(fn, '.') == NULL)
                strcat(fn, ".c");
            fd = cc_malloc(sizeof(lfs_file_t), 1, 1);
            if (fs_file_open(fd, fn, LFS_O_RDONLY) < LFS_ERR_OK) {
                cc_free(fd, 0);
                fd = NULL;
                fatal("could not open %s\\n", fn);
            }
            cc_free(fn, 0);
            int fl = fs_file_seek(fd, 0, SEEK_END);
            fs_file_seek(fd, 0, SEEK_SET);
            src_base = p = lp = cc_malloc(fl + 1, 1, 1);
            if (fs_file_read(fd, src_base, fl) != fl)
                fatal("error reading source");
            src_base[fl] = 0;
            fs_file_close(fd);
            cc_free(fd, 0);
            fd = 0;
        }"""
text = replace_exact(text, old_load_src, new_load_src, "load_src")

# 10. Safe launch with __dsb/__isb + full clobbers + setjmp for exit()
old_launch = """    // launch the user code
    printf("\\n");
    asm volatile("mov  %0, sp \\n" : "=r"(exit_sp));
    asm volatile("mov  r0, %2 \\n"
                 "push {r0}   \\n"
                 "mov  r0, %3 \\n"
                 "push {r0}   \\n"
                 "blx  %1     \\n"
                 "add  sp, #8 \\n"
                 "mov  %0, r0 \\n"
                 : "=r"(rslt)
                 : "r"(exe.entry | 1), "r"(argc), "r"(argv)
                 : "r0", "r1", "r2", "r3");
    // display the return code
    printf("\\nCC = %d\\n", rslt);"""

new_launch = """    // launch the compiled native ARM Thumb-2 code in SRAM
    if (setjmp(s_exit_jmp) == 0) {
        __dsb();
        __isb();
        asm volatile("mov  r0, %2 \\n"
                     "push {r0}   \\n"
                     "mov  r0, %3 \\n"
                     "push {r0}   \\n"
                     "blx  %1     \\n"
                     "add  sp, #8 \\n"
                     "mov  %0, r0 \\n"
                     : "=r"(rslt)
                     : "r"(exe.entry | 1), "r"(argc), "r"(argv)
                     : "r0", "r1", "r2", "r3", "r12", "lr", "memory");
    } else {
        rslt = s_exit_rc;
    }
    s_run_ok = true;"""
text = replace_exact(text, old_launch, new_launch, "launch")

# 11. Append public V OS vos_cc_* wrapper entry points
public_wrappers = """

/* --------------------------------------------------------------------------
 * Public V OS C Compiler Entry Points (RP2350 Native ARM Thumb-2)
 * -------------------------------------------------------------------------- */
bool vos_cc_is_native_arm(void) {
    return true;
}

const char *vos_cc_backend_name(void) {
    return "RP2350 Native ARM Thumb-2 (pshell-cc)";
}

int vos_cc_run_file(const char *path, int argc, char **argv,
                    vos_cc_print_fn out_fn, void *out_ctx, bool *out_ok) {
    if (out_ok) *out_ok = false;
    if (!path || !path[0]) return -1;

    char *local_argv[12];
    int n = 0;
    local_argv[n++] = "cc";
    local_argv[n++] = (char *)path;
    if (argc > 1 && argv) {
        for (int i = 1; i < argc && n < 11; i++) {
            local_argv[n++] = argv[i];
        }
    }
    local_argv[n] = NULL;

    vos_cc_rt_begin(out_fn, out_ctx);
    s_override_src = NULL;
    int rc = cc(0, n, local_argv);
    if (out_ok) *out_ok = s_run_ok;
    vos_cc_rt_end();
    return rc;
}

int vos_cc_run_source(const char *source, const char *name,
                      vos_cc_print_fn out_fn, void *out_ctx, bool *out_ok) {
    if (out_ok) *out_ok = false;
    if (!source) return -1;

    char *local_argv[3];
    local_argv[0] = "cc";
    local_argv[1] = (char *)(name ? name : "prog.c");
    local_argv[2] = NULL;

    vos_cc_rt_begin(out_fn, out_ctx);
    s_override_src = source;
    int rc = cc(0, 2, local_argv);
    s_override_src = NULL;
    if (out_ok) *out_ok = s_run_ok;
    vos_cc_rt_end();
    return rc;
}
"""
text = text + public_wrappers

DST.write_text(text, encoding="utf-8")
print(f"Generated {DST} ({len(text)} bytes)")
