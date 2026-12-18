/* V OS MicroPython embed port configuration */
#ifndef VOS_MPCONFIGPORT_H
#define VOS_MPCONFIGPORT_H

#include <port/mpconfigport_common.h>

/* Core Python 3 features (list/dict/set comprehensions, f-strings, classes,
 * generators, slicing, math, struct, collections, gc, sys, etc.) */
#define MICROPY_CONFIG_ROM_LEVEL                (MICROPY_CONFIG_ROM_LEVEL_CORE_FEATURES)

/* 100% portable C setjmp NLR & GC across x86_64 simulator and RP2350 ARM */
#define MICROPY_NLR_SETJMP                      (1)
#define MICROPY_GCREGS_SETJMP                   (1)

/* Compiler, GC, REPL continuation helper, double-precision floats */
#define MICROPY_ENABLE_COMPILER                 (1)
#define MICROPY_ENABLE_GC                       (1)
#define MICROPY_HELPER_REPL                     (1)
#define MICROPY_PY_FSTRINGS                     (1)
#define MICROPY_FLOAT_IMPL                      (MICROPY_FLOAT_IMPL_DOUBLE)
#define MICROPY_ERROR_REPORTING                 (MICROPY_ERROR_REPORTING_NORMAL)

/* Built-in standard modules */
#define MICROPY_PY_GC                           (1)
#define MICROPY_PY_MATH                         (1)
#define MICROPY_PY_CMATH                        (0)
#define MICROPY_PY_SYS                          (1)
#define MICROPY_PY_SYS_PLATFORM                 "vos-picocalc"
#define MICROPY_HW_BOARD_NAME                   "PicoCalc"
#define MICROPY_HW_MCU_NAME                     "RP2350B"
#define MICROPY_PY_SYS_EXIT                     (0)
#define MICROPY_PY_SYS_STDFILES                 (0)
#define MICROPY_PY_SYS_MODULES                  (1)
#define MICROPY_PY_SYS_PATH                     (1)
#define MICROPY_PY_BUILTINS_OPEN                (0)
#define MICROPY_PY_BUILTINS_INPUT               (0)
#define MICROPY_PY_BUILTINS_HELP                (1)
#define MICROPY_PY_BUILTINS_HELP_MODULES        (1)
#define MICROPY_PY_IO                           (1)
#define MICROPY_PY_IO_IOBASE                    (0)
#define MICROPY_PY_JSON                         (1)
#define MICROPY_PY_RANDOM                       (1)
#define MICROPY_PY_RANDOM_EXTRA_FUNCS           (1)
#define MICROPY_PY_BINASCII                     (1)
#define MICROPY_PY_BUILTINS_BYTES_HEX           (1)
#define MICROPY_PY_BINASCII_CRC32               (0)
#define MICROPY_PY_RE                           (1)
#define MICROPY_PY_RE_SUB                       (1)
#define MICROPY_PY_HEAPQ                        (1)
#define MICROPY_PY_HASHLIB                      (1)
#define MICROPY_PY_HASHLIB_SHA256               (1)
#define MICROPY_PY_HASHLIB_SHA1                 (0)
#define MICROPY_PY_HASHLIB_MD5                  (0)
#define MICROPY_PY_OS                           (0)
#define MICROPY_PY_TIME                         (0)
#define MICROPY_PY_PLATFORM                     (0)
#define MICROPY_PY_DEFLATE                      (0)
#define MICROPY_PY_ASYNCIO                      (0)
#define MICROPY_PY_FRAMEBUF                     (0)
#define MICROPY_PY_SELECT                       (0)
#define MICROPY_ENABLE_EXTERNAL_IMPORT          (1)
#define MICROPY_VFS                             (0)

/* Cooperative interrupt & watchdog hook so scripts never hang V OS */
#define MICROPY_KBD_EXCEPTION                   (1)
#define MICROPY_ENABLE_SCHEDULER                (1)
extern void vos_py_vm_hook(void);
extern void mp_hal_set_interrupt_char(int c);
#define MICROPY_VM_HOOK_LOOP                    vos_py_vm_hook();

extern uint32_t vos_py_seed_init(void);
#define MICROPY_PY_RANDOM_SEED_INIT_FUNC        (vos_py_seed_init())

/* Avoid libc / Pico SDK symbol clashes */
#define MICROPY_USE_INTERNAL_ERRNO              (1)
#define MICROPY_USE_INTERNAL_PRINTF             (0)

#endif /* VOS_MPCONFIGPORT_H */
