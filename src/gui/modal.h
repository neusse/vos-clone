#ifndef VOS_MODAL_H
#define VOS_MODAL_H

#include "hal/hal.h"
#include "gui/theme.h"

#include <stdbool.h>

typedef void (*modal_confirm_cb_t)(bool confirmed, void *ctx);
typedef void (*modal_path_cb_t)(const char *path, void *ctx);

void modal_init(void);
bool modal_is_open(void);
void modal_close(void);

/* Centered Yes/Cancel confirmation dialog */
void modal_confirm(const char *title, const char *message, const char *ok_label,
                   modal_confirm_cb_t cb, void *ctx);

/* Centered SD Storage Root file picker (ext_filter may be NULL or e.g. ".vs") */
void modal_open_file(const char *title, const char *start_dir, const char *ext_filter,
                     modal_path_cb_t cb, void *ctx);

/* Centered SD Storage Root Save As dialog (prompts on overwrite if file exists) */
void modal_save_file(const char *title, const char *start_dir, const char *default_name,
                     modal_path_cb_t cb, void *ctx);

/* Event & render hooks invoked by Window Manager */
bool modal_handle_event(const vos_event_t *evt);
void modal_render(const vos_theme_t *th);

#endif /* VOS_MODAL_H */
