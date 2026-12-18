#include "core/vos_log.h"
#ifndef VOS_TESTS
#include "hal/hal.h"
#endif

#include <stdarg.h>
#include <stdio.h>

static bool s_log_enabled = true;

void vos_log_set_enabled(bool enabled) {
    s_log_enabled = enabled;
}

bool vos_log_is_enabled(void) {
    return s_log_enabled;
}

void vos_log(const char *tag, const char *fmt, ...) {
    if (!s_log_enabled || !fmt) return;
#ifdef VOS_TESTS
    (void)tag;
    return;
#else
    uint32_t ms = hal_millis();
    static char s_msg[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_msg, sizeof(s_msg), fmt, ap);
    va_end(ap);

    printf("[%4u.%01us][%-4s] %s\n",
           (unsigned)(ms / 1000u), (unsigned)((ms / 100u) % 10u),
           tag ? tag : "SYS", s_msg);
#endif
}
