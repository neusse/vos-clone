#ifndef VOS_APPS_H
#define VOS_APPS_H

#include "gui/wm.h"

const vos_app_desc_t *app_sysinfo_desc(void);
const vos_app_desc_t *app_files_desc(void);
const vos_app_desc_t *app_calc_desc(void);
const vos_app_desc_t *app_mines_desc(void);
const vos_app_desc_t *app_notepad_desc(void);
const vos_app_desc_t *app_settings_desc(void);

/* Open a specific Storage Root file path in Text Pad */
void app_notepad_open_file(const char *path);

#endif /* VOS_APPS_H */
