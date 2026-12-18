#ifndef VOS_WM_H
#define VOS_WM_H

#include "hal/hal.h"
#include "gui/theme.h"

#include <stdbool.h>
#include <stdint.h>

#define VOS_TASKBAR_H   22
#define VOS_TITLEBAR_H  16
#define VOS_MAX_WINDOWS 8
#define VOS_MAX_APPS    24

typedef enum {
    VOS_CAT_UTILITIES = 0,
    VOS_CAT_GAMES,
    VOS_CAT_MEDIA,
    VOS_CAT_SYSTEM,
    VOS_CAT_COUNT
} vos_app_category_t;

typedef struct vos_window vos_window_t;

typedef struct {
    const char *id;
    const char *name;
    const char *short_label; /* Desktop icon label (<=7 chars) */
    vos_app_category_t category;
    int16_t default_w;
    int16_t default_h;
    void (*on_open)(vos_window_t *win);
    void (*on_close)(vos_window_t *win);
    void (*on_draw)(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th);
    void (*on_event)(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch);
    bool continuous_redraw; /* True for real-time animated apps (games, timer, script runner) */
} vos_app_desc_t;

struct vos_window {
    bool active;
    const vos_app_desc_t *app;
    char title[32];
    int16_t x, y, w, h;
    bool maximized;
    int16_t restore_x, restore_y, restore_w, restore_h;
    void *user_data;
};

void wm_init(void);
void wm_register_app(const vos_app_desc_t *app);
vos_window_t *wm_open_app(const char *app_id);
void wm_close_window(vos_window_t *win);
void wm_toggle_maximize(vos_window_t *win);

void wm_set_theme(int theme_index);
int  wm_get_theme_index(void);
const vos_theme_t *wm_get_theme(void);

void wm_mark_dirty(void);
bool wm_needs_redraw(void);
void wm_set_timer_badge(const char *text, bool alerting);
void wm_show_toast(const char *text, bool is_error);
bool wm_take_screenshot(char *out_path, size_t out_path_size);

bool wm_handle_event(const vos_event_t *evt);
void wm_render(void);

#endif /* VOS_WM_H */
