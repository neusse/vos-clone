#ifndef VOS_VSCRIPT_H
#define VOS_VSCRIPT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VS_NAME_MAX     24
#define VS_TITLE_MAX    64
#define VS_MAX_GLOBALS  256
#define VS_MAX_FUNCS    64
#define VS_MAX_LOCALS   32
#define VS_MAX_ARGS     8
#define VS_MAX_WIDGETS  64
#define VS_MAX_EVENTS   32
#define VS_EVQ_CAP      16
#define VS_MAX_DEPTH    100
#define VS_CON_MAX      8192

typedef enum {
    VS_STATUS_IDLE = 0,
    VS_STATUS_RUNNING,
    VS_STATUS_WAITING,
    VS_STATUS_FINISHED,
    VS_STATUS_STOPPED,
    VS_STATUS_ERROR
} vscript_status_t;

typedef enum {
    VS_WIDGET_LABEL = 0,
    VS_WIDGET_BUTTON,
    VS_WIDGET_BOX,
    VS_WIDGET_CANVAS
} vscript_widget_kind_t;

typedef enum {
    VS_MOUSE_DOWN = 0,
    VS_MOUSE_UP,
    VS_MOUSE_MOVE
} vscript_mouse_evt_t;

typedef struct {
    bool active;
    vscript_widget_kind_t kind;
    int x, y, w, h;
    bool has_explicit_size;
    bool visible;
    int32_t color;          /* 0xRRGGBB */
    int32_t bg;             /* 0xRRGGBB, or -1 for transparent/default */
    char text[128];
    uint16_t *pixels;       /* RGB565 pixel buffer in arena (canvas only) */
    uint32_t press_until_ms;/* Visual button depress feedback */
} vscript_widget_t;

typedef struct vscript_vm vscript_vm_t;

/* Lifecycle (arena must remain valid while VM is active; e.g. 2 MB PSRAM arena) */
vscript_vm_t *vscript_create(void *arena, size_t arena_size, uint32_t (*time_ms_fn)(void));
bool          vscript_load(vscript_vm_t *vm, const char *source, const char *default_title);
vscript_status_t vscript_step(vscript_vm_t *vm, uint32_t max_ops);
void          vscript_stop(vscript_vm_t *vm);

/* Input injection (coordinates in logical window client space) */
void vscript_push_mouse(vscript_vm_t *vm, vscript_mouse_evt_t type, int x, int y, bool left_down);
bool vscript_click_widget(vscript_vm_t *vm, int widget_idx);

/* State inspection for rendering & tests */
vscript_status_t       vscript_status(const vscript_vm_t *vm);
const char            *vscript_title(const vscript_vm_t *vm);
void                   vscript_window_size(const vscript_vm_t *vm, int *w, int *h, bool *has_explicit);
bool                   vscript_uses_pointer(const vscript_vm_t *vm);
const char            *vscript_console(const vscript_vm_t *vm, bool *active);
int                    vscript_widget_count(const vscript_vm_t *vm);
const vscript_widget_t *vscript_widget_get(const vscript_vm_t *vm, int idx);
int                    vscript_error_line(const vscript_vm_t *vm);
const char            *vscript_error_msg(const vscript_vm_t *vm);
bool                   vscript_get_global_num(const vscript_vm_t *vm, const char *name, double *out);
bool                   vscript_get_global_str(const vscript_vm_t *vm, const char *name, const char **out);

/* RGB888 <-> RGB565 helpers matching Volos q565 quantization */
uint16_t vscript_rgb888_to_565(uint32_t rgb);
uint32_t vscript_rgb565_to_888(uint16_t c565);

#endif /* VOS_VSCRIPT_H */
