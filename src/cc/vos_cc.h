#ifndef VOS_CC_H
#define VOS_CC_H

#include <stdbool.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/* On-device C compiler & native runtime for V OS:
 * - PicoCalc (RP2350): embedded lurk101/pshell ARM Thumb-2 C compiler running
 *   in a 32 KB executable internal SRAM arena (no reboot, full V OS hooks + UI).
 * - Simulator / Host Tests (Linux/WSL): host gcc -shared + dlopen running the
 *   exact same V OS C API (vos_* system, audio, storage, and UI window hooks). */

typedef void (*vos_cc_print_fn)(const char *text, void *ctx);

/* Compile and execute a .c file from the Storage Root (e.g. "/C/hello.c").
 * Returns main()'s integer exit code (or -1 on compile/load error). */
int vos_cc_run_file(const char *path, int argc, char **argv,
                    vos_cc_print_fn out_fn, void *out_ctx, bool *out_ok);

/* Compile and execute an in-memory C source string (used by tests & quick run). */
int vos_cc_run_source(const char *source, const char *name,
                      vos_cc_print_fn out_fn, void *out_ctx, bool *out_ok);

bool        vos_cc_is_native_arm(void);
const char *vos_cc_backend_name(void);

/* --------------------------------------------------------------------------
 * Output routing & lifecycle helpers (used by both ARM & Sim backends)
 * -------------------------------------------------------------------------- */
void vos_cc_rt_begin(vos_cc_print_fn out_fn, void *out_ctx);
void vos_cc_rt_end(void);
int  vos_cc_printf(const char *fmt, ...);
int  vos_cc_vprintf(const char *fmt, va_list ap);
void vos_cc_puts_raw(const char *s);
bool vos_cc_abort_requested(void);
void vos_cc_request_abort(void);

/* --------------------------------------------------------------------------
 * Exported V OS C API hooks callable from compiled user C programs
 * -------------------------------------------------------------------------- */
/* System, Audio & Storage */
int  vos_cc_api_millis(void);
void vos_cc_api_sleep(int ms);
void vos_cc_api_beep(int freq_hz, int ms);
int  vos_cc_api_battery(void);
int  vos_cc_api_wifi_ok(void);
int  vos_cc_api_rand(void);
int  vos_cc_api_read_file(const char *path, char *buf, int max_len);
int  vos_cc_api_write_file(const char *path, const char *buf, int len);
int  vos_cc_api_screenshot(void);

/* Interactive UI Window, Graphics & Immediate-Mode Widgets */
int  vos_cc_api_ui_open(const char *title, int w, int h);
void vos_cc_api_ui_close(void);
int  vos_cc_api_ui_running(void);
void vos_cc_api_ui_present(void);
int  vos_cc_api_win_w(void);
int  vos_cc_api_win_h(void);

int  vos_cc_api_rgb(int r, int g, int b);
void vos_cc_api_clear(int color);
void vos_cc_api_pixel(int x, int y, int color);
void vos_cc_api_line(int x0, int y0, int x1, int y1, int color);
void vos_cc_api_rect(int x, int y, int w, int h, int color);
void vos_cc_api_fill_rect(int x, int y, int w, int h, int color);
void vos_cc_api_circle(int cx, int cy, int r, int color);
void vos_cc_api_fill_circle(int cx, int cy, int r, int color);
void vos_cc_api_text(int x, int y, const char *s, int color);
void vos_cc_api_panel(int x, int y, int w, int h, int sunken);
int  vos_cc_api_button(int x, int y, int w, int h, const char *label);

int  vos_cc_api_mouse_x(void);
int  vos_cc_api_mouse_y(void);
int  vos_cc_api_mouse_down(void);
int  vos_cc_api_mouse_clicked(void);
int  vos_cc_api_key(void);

#endif /* VOS_CC_H */
