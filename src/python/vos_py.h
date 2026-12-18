#ifndef VOS_PY_H
#define VOS_PY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef void (*vos_py_out_cb_t)(const char *data, size_t len, void *ctx);

/* Initialize MicroPython VM (allocates 1 MB PSRAM heap with 64 KB SRAM fallback).
 * stack_marker should be the address of a local variable near the top of main/caller stack. */
bool vos_py_init(void *stack_marker);
void vos_py_reset(void *stack_marker);
bool vos_py_is_ready(void);

/* Set output sink for print(), REPL results, and tracebacks */
void vos_py_set_output(vos_py_out_cb_t cb, void *ctx);

/* Set callback invoked when Python calls vos.clear() */
typedef void (*vos_py_clear_cb_t)(void *ctx);
void vos_py_set_clear_cb(vos_py_clear_cb_t cb, void *ctx);

/* Returns true if a multi-line REPL input needs continuation ("... ") */
bool vos_py_repl_needs_more(const char *src);

/* Execute a single REPL statement/expression (prints expression result automatically) */
bool vos_py_exec_repl(const char *src);

/* Execute a multi-line script string (file input mode) */
bool vos_py_exec_file_str(const char *src, const char *filename);

/* Load and execute a .py file from the V OS Storage Root (SD / sim-sd) */
bool vos_py_run_file(const char *path);

/* Request KeyboardInterrupt (Ctrl+C) for a running script */
void vos_py_request_interrupt(void);

/* Query heap stats (total bytes, free bytes) */
void vos_py_mem_info(size_t *total_bytes, size_t *free_bytes);

#endif /* VOS_PY_H */
