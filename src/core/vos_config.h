#ifndef VOS_CONFIG_H
#define VOS_CONFIG_H

#include "core/vos_fs.h"

#include <stdbool.h>
#include <stdint.h>

#define VOS_CONFIG_PATH "/System/config.ini"

typedef struct {
    int theme_index;
    uint8_t backlight;
    bool sound_enabled;
    bool cursor_mode;
    char startup_app[64];
    char wifi_ssid[64];
    char wifi_pass[64];
    int8_t tz_offset_hours; /* -12..+14 */
    bool clock_24h;
    bool usb_log;
    char ntp_server[64];
} vos_config_t;

void         vos_config_defaults(vos_config_t *cfg);
vos_fs_err_t vos_config_load(vos_config_t *cfg);
vos_fs_err_t vos_config_save(const vos_config_t *cfg);

#endif /* VOS_CONFIG_H */
