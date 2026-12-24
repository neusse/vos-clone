#ifndef VOS_APPS_H
#define VOS_APPS_H

#include "gui/wm.h"

const vos_app_desc_t *app_sysinfo_desc(void);
const vos_app_desc_t *app_files_desc(void);
const vos_app_desc_t *app_vscript_desc(void);
const vos_app_desc_t *app_sheet_desc(void);
const vos_app_desc_t *app_calc_desc(void);
const vos_app_desc_t *app_timer_desc(void);
const vos_app_desc_t *app_terminal_desc(void);
const vos_app_desc_t *app_ftp_desc(void);
const vos_app_desc_t *app_mines_desc(void);
const vos_app_desc_t *app_breakout_desc(void);
const vos_app_desc_t *app_comets_desc(void);
const vos_app_desc_t *app_pinball_desc(void);
const vos_app_desc_t *app_notepad_desc(void);
const vos_app_desc_t *app_settings_desc(void);

/* Background tick hooks */
void app_timer_tick(void);

/* Cross-app openers */
void app_notepad_open_file(const char *path);
void app_vscript_open_file(const char *path, bool auto_run);
void app_sheet_open_file(const char *path);
void app_terminal_run_py(const char *path);
void app_terminal_run_c(const char *path);

#endif /* VOS_APPS_H */
