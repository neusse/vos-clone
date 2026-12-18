#include "python/vos_py.h"
#include "core/vos_fs.h"
#ifndef VOS_TESTS
#include "hal/hal.h"
#include "core/vos_net.h"
#endif

#include "py/builtin.h"
#include "py/compile.h"
#include "py/gc.h"
#include "py/lexer.h"
#include "py/mperrno.h"
#include "py/mphal.h"
#include "py/repl.h"
#include "py/runtime.h"
#include "py/stackctrl.h"
#include "shared/runtime/gchelper.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VOS_PY_PSRAM_HEAP_BYTES (1024u * 1024u) /* 1 MB heap in QMI PSRAM */
#define VOS_PY_SRAM_FALLBACK    (64u * 1024u)   /* 64 KB fallback if no PSRAM */
#define VOS_PY_MAX_SCRIPT_BYTES (32u * 1024u)
#define VOS_PY_EXEC_TIMEOUT_MS  8000u           /* Safety watchdog for runaway loops */

static uint8_t *s_py_heap = NULL;
static size_t   s_py_heap_size = 0;
static void    *s_stack_top = NULL;
static bool     s_py_ready = false;

#ifdef VOS_TESTS
static uint8_t s_test_heap[128u * 1024u];
#else
static uint8_t *s_fallback_heap = NULL;
#endif

static vos_py_out_cb_t   s_out_cb = NULL;
static void             *s_out_ctx = NULL;
static vos_py_clear_cb_t s_clear_cb = NULL;
static void             *s_clear_ctx = NULL;

static volatile bool s_interrupt_req = false;
static uint32_t      s_exec_start_ms = 0;
static uint32_t      s_vm_loop_ticks = 0;
static bool          s_in_exec = false;

static void emit_out(const char *str, size_t len) {
    if (!str || len == 0) return;
    if (s_out_cb) {
        s_out_cb(str, len, s_out_ctx);
    } else {
        printf("%.*s", (int)len, str);
    }
}

void mp_hal_stdout_tx_strn_cooked(const char *str, size_t len) {
    emit_out(str, len);
}

mp_uint_t mp_hal_stdout_tx_strn(const char *str, size_t len) {
    emit_out(str, len);
    return len;
}

void mp_hal_stdout_tx_str(const char *str) {
    if (str) emit_out(str, strlen(str));
}

void mp_hal_set_interrupt_char(int c) {
    (void)c;
}

static mp_obj_t vos_builtin_open(size_t n_args, const mp_obj_t *args, mp_map_t *kwargs) {
    (void)n_args; (void)args; (void)kwargs;
    mp_raise_msg(&mp_type_NotImplementedError, MP_ERROR_TEXT("use vos.read() / vos.write()"));
}
MP_DEFINE_CONST_FUN_OBJ_KW(mp_builtin_open_obj, 1, vos_builtin_open);

/* External module import hooks backed by V OS Storage Root (SD / sim-sd) */
mp_import_stat_t mp_import_stat(const char *path) {
    if (!path || !path[0] || !vos_fs_is_mounted()) {
        return MP_IMPORT_STAT_NO_EXIST;
    }
    vos_fs_stat_t st;
    if (vos_fs_stat(path, &st) != VOS_FS_OK) {
        return MP_IMPORT_STAT_NO_EXIST;
    }
    return st.is_dir ? MP_IMPORT_STAT_DIR : MP_IMPORT_STAT_FILE;
}

mp_lexer_t *mp_lexer_new_from_file(qstr filename) {
    const char *path = qstr_str(filename);
    if (!path || !path[0] || !vos_fs_is_mounted()) {
        mp_raise_OSError(MP_ENOENT);
    }
    vos_fs_stat_t st;
    if (vos_fs_stat(path, &st) != VOS_FS_OK || st.is_dir) {
        mp_raise_OSError(MP_ENOENT);
    }
    if (st.size == 0) {
        /* Empty __init__.py or empty module */
        return mp_lexer_new_from_str_len(filename, "", 0, 0);
    }
    if (st.size > VOS_PY_MAX_SCRIPT_BYTES) {
        mp_raise_ValueError(MP_ERROR_TEXT("module exceeds 32 KB limit"));
    }
    vos_file_t *f = NULL;
    if (vos_fs_open(path, VOS_FS_READ, &f) != VOS_FS_OK) {
        mp_raise_OSError(MP_ENOENT);
    }
    char *buf = m_new(char, st.size);
    size_t n = 0;
    vos_fs_err_t err = vos_fs_read(f, buf, st.size, &n);
    vos_fs_close(f);
    if (err != VOS_FS_OK) {
        m_del(char, buf, st.size);
        mp_raise_OSError(MP_EIO);
    }
    return mp_lexer_new_from_str_len(filename, buf, n, st.size);
}

void vos_py_invoke_clear(void) {
    if (s_clear_cb) s_clear_cb(s_clear_ctx);
}

uint32_t vos_py_seed_init(void) {
#ifndef VOS_TESTS
    return hal_millis() ^ 0xA53C9E21u;
#else
    return 0x12345678u;
#endif
}

/* Called periodically inside MicroPython's VM bytecode loop */
void vos_py_vm_hook(void) {
    if (!s_in_exec) return;
    s_vm_loop_ticks++;
    if ((s_vm_loop_ticks & 0xFFu) != 0u) return;

    if (s_interrupt_req) {
        s_interrupt_req = false;
        mp_sched_keyboard_interrupt();
        return;
    }

#ifndef VOS_TESTS
    /* Poll keyboard for Ctrl+C during long-running scripts */
    vos_event_t evt;
    if (hal_poll_event(&evt)) {
        if (evt.type == VOS_EVT_KEY_DOWN && (evt.mods & 0x02u) &&
            (evt.key == 'c' || evt.key == 'C')) {
            mp_sched_keyboard_interrupt();
            return;
        }
    }
    if (hal_millis() - s_exec_start_ms > VOS_PY_EXEC_TIMEOUT_MS) {
        mp_sched_keyboard_interrupt();
    }
#else
    if (s_vm_loop_ticks > 200000u) {
        mp_sched_keyboard_interrupt();
    }
#endif
}

void gc_collect(void) {
    gc_collect_start();
    gc_helper_collect_regs_and_stack();
    gc_collect_end();
}

void nlr_jump_fail(void *val) {
    (void)val;
    emit_out("FATAL: uncaught MicroPython NLR\n", 32);
    for (;;) {
    }
}

void vos_py_set_output(vos_py_out_cb_t cb, void *ctx) {
    s_out_cb = cb;
    s_out_ctx = ctx;
}

void vos_py_set_clear_cb(vos_py_clear_cb_t cb, void *ctx) {
    s_clear_cb = cb;
    s_clear_ctx = ctx;
}

bool vos_py_init(void *stack_marker) {
    if (s_py_ready) return true;

    if (!s_py_heap) {
#ifdef VOS_TESTS
        s_py_heap = s_test_heap;
        s_py_heap_size = sizeof(s_test_heap);
#else
        s_py_heap = (uint8_t *)hal_psram_alloc(VOS_PY_PSRAM_HEAP_BYTES);
        if (s_py_heap) {
            s_py_heap_size = VOS_PY_PSRAM_HEAP_BYTES;
        } else {
            if (!s_fallback_heap) {
                s_fallback_heap = (uint8_t *)malloc(VOS_PY_SRAM_FALLBACK);
            }
            s_py_heap = s_fallback_heap;
            s_py_heap_size = s_py_heap ? VOS_PY_SRAM_FALLBACK : 0u;
        }
#endif
    }
    if (!s_py_heap || s_py_heap_size == 0) return false;

    if (stack_marker) {
        s_stack_top = stack_marker;
    }
    if (!s_stack_top) {
        volatile int dummy = 0;
        s_stack_top = (void *)&dummy;
    }

    mp_stack_set_top(s_stack_top);
    gc_init(s_py_heap, s_py_heap + s_py_heap_size);
    mp_init();

    /* Configure sys.path so `import foo` searches /Python, /Python/lib, and / */
    mp_obj_list_t *path_list = MP_OBJ_TO_PTR(mp_sys_path);
    path_list->len = 0;
    mp_obj_list_append(mp_sys_path, mp_obj_new_str("/Python", 7));
    mp_obj_list_append(mp_sys_path, mp_obj_new_str("/Python/lib", 11));
    mp_obj_list_append(mp_sys_path, mp_obj_new_str("/", 1));

    s_py_ready = true;
    return true;
}

void vos_py_reset(void *stack_marker) {
    if (s_py_ready) {
        mp_deinit();
        s_py_ready = false;
    }
    (void)vos_py_init(stack_marker ? stack_marker : s_stack_top);
}

bool vos_py_is_ready(void) {
    return s_py_ready;
}

bool vos_py_repl_needs_more(const char *src) {
    if (!src) return false;
    return mp_repl_continue_with_input(src);
}

static bool exec_internal(const char *src, const char *filename, mp_parse_input_kind_t kind) {
    if (!s_py_ready || !src) return false;

    volatile int stack_anchor = 0;
    (void)stack_anchor;

    s_interrupt_req = false;
    s_vm_loop_ticks = 0;
#ifndef VOS_TESTS
    s_exec_start_ms = hal_millis();
#else
    s_exec_start_ms = 0;
#endif
    s_in_exec = true;

    volatile bool ok = true;
    nlr_buf_t nlr;
    if (nlr_push(&nlr) == 0) {
        qstr src_name = (filename && filename[0])
                        ? qstr_from_str(filename)
                        : MP_QSTR__lt_stdin_gt_;
        mp_lexer_t *lex = mp_lexer_new_from_str_len(src_name, src, strlen(src), 0);
        mp_parse_tree_t parse_tree = mp_parse(lex, kind);
        mp_obj_t module_fun = mp_compile(&parse_tree, src_name, kind == MP_PARSE_SINGLE_INPUT);
        mp_call_function_0(module_fun);
        nlr_pop();
    } else {
        mp_obj_print_exception(&mp_plat_print, (mp_obj_t)nlr.ret_val);
        ok = false;
    }

    s_in_exec = false;
    return ok;
}

bool vos_py_exec_repl(const char *src) {
    return exec_internal(src, "<repl>", MP_PARSE_SINGLE_INPUT);
}

bool vos_py_exec_file_str(const char *src, const char *filename) {
    return exec_internal(src, filename ? filename : "<script>", MP_PARSE_FILE_INPUT);
}

bool vos_py_run_file(const char *path) {
    if (!s_py_ready || !path || !path[0]) return false;
    if (!vos_fs_is_mounted()) {
        emit_out("Error: SD card not mounted\n", 27);
        return false;
    }

    vos_fs_stat_t st;
    if (vos_fs_stat(path, &st) != VOS_FS_OK || st.is_dir) {
        char msg[96];
        int n = snprintf(msg, sizeof(msg), "Error: file not found: %.60s\n", path);
        if (n > 0) emit_out(msg, (size_t)n);
        return false;
    }
    if (st.size > VOS_PY_MAX_SCRIPT_BYTES) {
        emit_out("Error: script exceeds 32 KB limit\n", 34);
        return false;
    }

    char *buf = (char *)malloc(st.size + 1u);
    if (!buf) {
        emit_out("Error: out of memory reading script\n", 36);
        return false;
    }

    vos_file_t *f = NULL;
    if (vos_fs_open(path, VOS_FS_READ, &f) != VOS_FS_OK) {
        free(buf);
        emit_out("Error: cannot open script\n", 26);
        return false;
    }
    size_t n = 0;
    vos_fs_err_t err = vos_fs_read(f, buf, st.size, &n);
    vos_fs_close(f);
    if (err != VOS_FS_OK) {
        free(buf);
        emit_out("Error: read failed\n", 19);
        return false;
    }
    buf[n] = '\0';

    bool ok = vos_py_exec_file_str(buf, path);
    free(buf);
    return ok;
}

void vos_py_request_interrupt(void) {
    s_interrupt_req = true;
}

void vos_py_mem_info(size_t *total_bytes, size_t *free_bytes) {
    if (!s_py_ready) {
        if (total_bytes) *total_bytes = 0;
        if (free_bytes)  *free_bytes = 0;
        return;
    }
    gc_info_t info;
    gc_info(&info);
    if (total_bytes) *total_bytes = info.total;
    if (free_bytes)  *free_bytes = info.free;
}
