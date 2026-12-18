#include "apps/apps.h"
#include "core/vos_ftp.h"
#include "core/vos_fs.h"
#include "core/vos_net.h"
#include "gui/gfx.h"

#include <stdio.h>
#include <string.h>

static void ftp_open(vos_window_t *win) {
    (void)win;
    /* Auto-start FTP server on open when Wi-Fi is already up */
    if (!vos_ftp_is_running() && vos_net_wifi_state() == VOS_WIFI_CONNECTED) {
        (void)vos_ftp_start();
    }
}

static void ftp_close(vos_window_t *win) {
    (void)win;
    vos_ftp_stop();
}

static void ftp_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win; (void)ch;
    int16_t x = (int16_t)(cx + 8);
    int16_t y = (int16_t)(cy + 6);
    int16_t bw = (int16_t)(cw - 16);
    char line[56];

    bool running = vos_ftp_is_running();
    bool wifi_ok = (vos_net_wifi_state() == VOS_WIFI_CONNECTED);

    gfx_text(x, y, "Wi-Fi FTP File Server", th->accent);
    y = (int16_t)(y + 13);
    gfx_hline(x, y, bw, th->border_dark);
    y = (int16_t)(y + 6);

    snprintf(line, sizeof(line), "State : %.24s", vos_ftp_status_text());
    gfx_text(x, y, line, running ? th->accent : th->text);
    y = (int16_t)(y + 13);

    snprintf(line, sizeof(line), "SD    : %s", vos_fs_is_mounted() ? "Mounted OK" : "No SD Card!");
    gfx_text(x, y, line, vos_fs_is_mounted() ? th->text : th->danger);
    y = (int16_t)(y + 13);

    char ip[24] = "";
    if (!vos_net_get_ip(ip, sizeof(ip))) {
        snprintf(ip, sizeof(ip), "<connect Wi-Fi>");
    }

    /* Connection info card */
    gfx_panel_sunken(x, y, bw, 56, th, th->field_bg);
    snprintf(line, sizeof(line), "Host: %.20s", ip);
    gfx_text((int16_t)(x + 6), (int16_t)(y + 6), line, th->field_text);
    snprintf(line, sizeof(line), "Port: %u (Passive PASV)", (unsigned)vos_ftp_port());
    gfx_text((int16_t)(x + 6), (int16_t)(y + 20), line, th->field_text);
    snprintf(line, sizeof(line), "User: %s / %s", VOS_FTP_DEFAULT_USER, VOS_FTP_DEFAULT_PASS);
    gfx_text((int16_t)(x + 6), (int16_t)(y + 34), line, th->accent);
    y = (int16_t)(y + 62);

    snprintf(line, sizeof(line), "Transfers: %u", (unsigned)vos_ftp_transfer_count());
    gfx_text(x, y, line, th->text_dim);
    y = (int16_t)(y + 15);

    /* Action buttons */
    gfx_button(x, y, 102, 20, running ? "Stop FTP" : "Start FTP", th, running, !running && wifi_ok);
    gfx_button((int16_t)(x + 108), y, 102, 20, "Wi-Fi Setup", th, false, !wifi_ok);
    y = (int16_t)(y + 26);

    gfx_text(x, y, "F10 shots -> /Images/", th->text_dim);
    gfx_text(x, (int16_t)(y + 11), "Closing window stops FTP.", th->text_dim);
}

static void ftp_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win; (void)cw; (void)ch;
    int16_t x = (int16_t)(cx + 8);
    int16_t by = (int16_t)(cy + 6 + 13 + 6 + 13 + 13 + 62 + 15);

    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        vos_rect_t r_tog  = { x, by, 102, 20 };
        vos_rect_t r_wifi = { (int16_t)(x + 108), by, 102, 20 };
        if (vos_rect_contains(r_tog, evt->x, evt->y)) {
            if (vos_ftp_is_running()) {
                vos_ftp_stop();
                hal_beep(520, 20);
            } else {
                bool ok = vos_ftp_start();
                hal_beep(ok ? 1175 : 260, ok ? 22 : 45);
            }
            return;
        }
        if (vos_rect_contains(r_wifi, evt->x, evt->y)) {
            extern void app_settings_open_wifi_tab(void);
            app_settings_open_wifi_tab();
            wm_open_app("settings");
            return;
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == ' ' || evt->key == VOS_KEY_ENTER) {
            if (vos_ftp_is_running()) {
                vos_ftp_stop();
                hal_beep(520, 20);
            } else {
                bool ok = vos_ftp_start();
                hal_beep(ok ? 1175 : 260, ok ? 22 : 45);
            }
        }
    }
}

static const vos_app_desc_t s_ftp_app = {
    .id                = "ftp",
    .name              = "FTP Server",
    .short_label       = "FTP",
    .category          = VOS_CAT_UTILITIES,
    .default_w         = 236,
    .default_h         = 206,
    .on_open           = ftp_open,
    .on_close          = ftp_close,
    .on_draw           = ftp_draw,
    .on_event          = ftp_event,
    .continuous_redraw = false
};

const vos_app_desc_t *app_ftp_desc(void) {
    return &s_ftp_app;
}
