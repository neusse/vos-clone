#include "hal/hal.h"
#include "gui/wm.h"
#include "apps/apps.h"

int main(void) {
    if (!hal_init()) {
        return 1;
    }

    wm_init();
    wm_register_app(app_sysinfo_desc());
    wm_register_app(app_calc_desc());
    wm_register_app(app_mines_desc());
    wm_register_app(app_notepad_desc());
    wm_register_app(app_settings_desc());

    /* Open System Info at boot for immediate hardware verification */
    wm_open_app("sysinfo");

    bool running = true;
    uint32_t last_frame_ms = 0;

    while (running) {
        vos_event_t evt;
        while (hal_poll_event(&evt)) {
            if (!wm_handle_event(&evt)) {
                running = false;
                break;
            }
        }

        uint32_t now = hal_millis();
        if (now - last_frame_ms >= 33u) { /* ~30 FPS smooth refresh */
            last_frame_ms = now;
            wm_render();
            hal_present();
        } else {
            hal_sleep_ms(2);
        }
    }

    hal_shutdown();
    return 0;
}
