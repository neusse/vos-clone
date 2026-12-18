#include "core/vos_config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VOS_MAX_THEME_INDEX 3
#define VOS_MIN_BACKLIGHT   20

void vos_config_defaults(vos_config_t *cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->theme_index   = 0;
    cfg->backlight     = 200;
    cfg->sound_enabled = true;
    cfg->cursor_mode   = true;
    cfg->startup_app[0]  = '\0';
    cfg->wifi_ssid[0]    = '\0';
    cfg->wifi_pass[0]    = '\0';
    cfg->tz_offset_hours = 0;
    cfg->clock_24h       = true;
    cfg->usb_log         = true;
    snprintf(cfg->ntp_server, sizeof(cfg->ntp_server), "pool.ntp.org");
}

static char *trim_inplace(char *s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

static void apply_kv(vos_config_t *cfg, const char *key, const char *val) {
    if (strcmp(key, "theme") == 0) {
        int v = atoi(val);
        if (v < 0) v = 0;
        if (v > VOS_MAX_THEME_INDEX) v = VOS_MAX_THEME_INDEX;
        cfg->theme_index = v;
    } else if (strcmp(key, "backlight") == 0) {
        int v = atoi(val);
        if (v < VOS_MIN_BACKLIGHT) v = VOS_MIN_BACKLIGHT;
        if (v > 255) v = 255;
        cfg->backlight = (uint8_t)v;
    } else if (strcmp(key, "sound") == 0) {
        cfg->sound_enabled = (atoi(val) != 0);
    } else if (strcmp(key, "cursor_mode") == 0) {
        cfg->cursor_mode = (atoi(val) != 0);
    } else if (strcmp(key, "startup_app") == 0) {
        snprintf(cfg->startup_app, sizeof(cfg->startup_app), "%s", val);
    } else if (strcmp(key, "wifi_ssid") == 0) {
        snprintf(cfg->wifi_ssid, sizeof(cfg->wifi_ssid), "%s", val);
    } else if (strcmp(key, "wifi_pass") == 0) {
        snprintf(cfg->wifi_pass, sizeof(cfg->wifi_pass), "%s", val);
    } else if (strcmp(key, "tz_offset") == 0) {
        int v = atoi(val);
        if (v < -12) v = -12;
        if (v > 14)  v = 14;
        cfg->tz_offset_hours = (int8_t)v;
    } else if (strcmp(key, "clock_24h") == 0) {
        cfg->clock_24h = (atoi(val) != 0);
    } else if (strcmp(key, "usb_log") == 0) {
        cfg->usb_log = (atoi(val) != 0);
    } else if (strcmp(key, "ntp_server") == 0) {
        if (val[0]) snprintf(cfg->ntp_server, sizeof(cfg->ntp_server), "%s", val);
    }
}

vos_fs_err_t vos_config_load(vos_config_t *cfg) {
    if (!cfg) return VOS_FS_ERR_INVALID_PATH;
    vos_config_defaults(cfg);

    if (!vos_fs_is_mounted()) {
        return VOS_FS_ERR_NO_MEDIA;
    }

    vos_file_t *f = NULL;
    vos_fs_err_t err = vos_fs_open(VOS_CONFIG_PATH, VOS_FS_READ, &f);
    if (err != VOS_FS_OK) {
        return err;
    }

    static char buf[1024];
    size_t n = 0;
    err = vos_fs_read(f, buf, sizeof(buf) - 1, &n);
    vos_fs_close(f);
    if (err != VOS_FS_OK) {
        return err;
    }
    buf[n] = '\0';

    char *p = buf;
    while (*p) {
        char *line = p;
        char *nl = strchr(p, '\n');
        if (nl) {
            *nl = '\0';
            p = nl + 1;
        } else {
            p += strlen(p);
        }

        char *t = trim_inplace(line);
        if (t[0] == '\0' || t[0] == '#' || t[0] == ';') {
            continue;
        }
        char *eq = strchr(t, '=');
        if (!eq) continue;
        *eq = '\0';
        char *k = trim_inplace(t);
        char *v = trim_inplace(eq + 1);
        apply_kv(cfg, k, v);
    }

    return VOS_FS_OK;
}

vos_fs_err_t vos_config_save(const vos_config_t *cfg) {
    if (!cfg) return VOS_FS_ERR_INVALID_PATH;
    if (!vos_fs_is_mounted()) return VOS_FS_ERR_NO_MEDIA;

    (void)vos_fs_mkdir("/System");

    static char out[768];
    int len = snprintf(
        out, sizeof(out),
        "# V OS Configuration\n"
        "theme=%d\n"
        "backlight=%u\n"
        "sound=%d\n"
        "cursor_mode=%d\n"
        "startup_app=%s\n"
        "wifi_ssid=%s\n"
        "wifi_pass=%s\n"
        "tz_offset=%d\n"
        "clock_24h=%d\n"
        "usb_log=%d\n"
        "ntp_server=%s\n",
        cfg->theme_index,
        (unsigned)cfg->backlight,
        cfg->sound_enabled ? 1 : 0,
        cfg->cursor_mode ? 1 : 0,
        cfg->startup_app,
        cfg->wifi_ssid,
        cfg->wifi_pass,
        (int)cfg->tz_offset_hours,
        cfg->clock_24h ? 1 : 0,
        cfg->usb_log ? 1 : 0,
        cfg->ntp_server[0] ? cfg->ntp_server : "pool.ntp.org"
    );
    if (len < 0 || (size_t)len >= sizeof(out)) {
        return VOS_FS_ERR_IO;
    }

    vos_file_t *f = NULL;
    vos_fs_err_t err = vos_fs_open(VOS_CONFIG_PATH, VOS_FS_WRITE | VOS_FS_CREATE | VOS_FS_TRUNC, &f);
    if (err != VOS_FS_OK) {
        return err;
    }
    size_t written = 0;
    err = vos_fs_write(f, out, (size_t)len, &written);
    vos_fs_err_t cerr = vos_fs_close(f);
    if (err != VOS_FS_OK) return err;
    return cerr;
}
