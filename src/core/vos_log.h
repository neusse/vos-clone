#ifndef VOS_LOG_H
#define VOS_LOG_H

#include <stdbool.h>

void vos_log_set_enabled(bool enabled);
bool vos_log_is_enabled(void);

/* Lightweight event-only logger routed to USB CDC serial (stdout).
 * Safe to call when no USB terminal is attached; zero-cost when disabled. */
void vos_log(const char *tag, const char *fmt, ...);

#endif /* VOS_LOG_H */
