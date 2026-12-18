#include "hal/hal.h"
#include "core/vos_fs.h"
#include "core/vos_config.h"
#include "core/vos_log.h"
#include "core/vos_net.h"
#include "core/vos_ftp.h"
#include "gui/wm.h"
#include "apps/apps.h"
#include "python/vos_py.h"

int main(void) {
    volatile int stack_top = 0;
    if (!hal_init()) {
        return 1;
    }

    /* Initialize embedded MicroPython VM (1 MB QMI PSRAM heap, 64 KB SRAM fallback) */
    (void)vos_py_init((void *)&stack_top);

    /* Initialize Storage Root (MicroSD on PicoCalc, ./sim-sd on Simulator) */
    vos_fs_init(NULL);
    bool sd_ok = (vos_fs_mount() == VOS_FS_OK);
    if (sd_ok) {
        (void)vos_fs_ensure_layout();
    }

    vos_config_t cfg;
    vos_fs_err_t cfg_err = vos_config_load(&cfg);
    vos_log_set_enabled(cfg.usb_log);
    vos_log("BOOT", "SD=%s cfg=%d ssid='%s' tz=%d log=%d",
            sd_ok ? "OK" : "NONE", (int)cfg_err, cfg.wifi_ssid,
            (int)cfg.tz_offset_hours, cfg.usb_log ? 1 : 0);

    /* Apply persisted NTP/clock settings and auto-connect saved Wi-Fi in background */
    vos_net_set_tz_offset(cfg.tz_offset_hours);
    vos_net_set_clock_24h(cfg.clock_24h);
    vos_net_set_ntp_server(cfg.ntp_server);
    if (cfg.wifi_ssid[0]) {
        (void)vos_net_connect(cfg.wifi_ssid, cfg.wifi_pass);
    }

    wm_init();
    wm_set_theme(cfg.theme_index);
    hal_set_backlight(cfg.backlight);
    hal_set_sound_enabled(cfg.sound_enabled);
    hal_set_cursor_mode(cfg.cursor_mode);

    wm_register_app(app_sysinfo_desc());
    wm_register_app(app_files_desc());
    wm_register_app(app_vscript_desc());
    wm_register_app(app_sheet_desc());
    wm_register_app(app_calc_desc());
    wm_register_app(app_timer_desc());
    wm_register_app(app_terminal_desc());
    wm_register_app(app_ftp_desc());
    wm_register_app(app_notepad_desc());
    wm_register_app(app_mines_desc());
    wm_register_app(app_breakout_desc());
    wm_register_app(app_comets_desc());
    wm_register_app(app_pinball_desc());
    wm_register_app(app_settings_desc());

    /* Open System Info at boot for immediate hardware verification */
    wm_open_app("sysinfo");

    bool running = true;
    uint32_t last_frame_ms = 0;
    uint32_t last_busy_evt_ms = 0;

    while (running) {
        vos_ftp_poll();
        if (vos_ftp_is_busy()) {
            /* Dedicate Core 0 + SPI SD + Wi-Fi to active FTP transfer, yielding 1ms so
             * CYW43439's background lwIP worker acquires the lock cleanly, while still
             * polling keyboard every 150ms so Space/Esc can abort if needed. */
            uint32_t now = hal_millis();
            if (now - last_busy_evt_ms >= 150u) {
                last_busy_evt_ms = now;
                vos_event_t evt;
                while (hal_poll_event(&evt)) {
                    if (!wm_handle_event(&evt)) {
                        running = false;
                        break;
                    }
                }
            }
            hal_sleep_ms(1);
            continue;
        }

        vos_fs_poll();
        vos_net_poll();
        app_timer_tick();

        vos_event_t evt;
        while (hal_poll_event(&evt)) {
            if (!wm_handle_event(&evt)) {
                running = false;
                break;
            }
        }

        uint32_t now = hal_millis();
        if (now - last_frame_ms >= 33u && wm_needs_redraw()) { /* ~30 FPS when dirty/animating */
            last_frame_ms = now;
            wm_render();
            hal_present();
        } else {
            hal_sleep_ms(2);
        }
    }

    vos_ftp_stop();
    vos_fs_unmount();
    hal_shutdown();
    return 0;
}
