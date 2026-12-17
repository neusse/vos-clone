#include "apps/apps.h"
#include "gui/gfx.h"
#include "gui/wm.h"

#include <stdio.h>
#include <string.h>

#define TIMER_MAX_LAPS 5

typedef struct {
    int tab; /* 0 = Stopwatch, 1 = Countdown */

    /* Stopwatch */
    bool sw_running;
    uint32_t sw_elapsed_ms;
    uint32_t sw_last_ms;
    uint32_t laps[TIMER_MAX_LAPS];
    int lap_count;

    /* Countdown */
    bool cd_running;
    bool cd_alarm;
    uint32_t cd_preset_ms;
    uint32_t cd_remain_ms;
    uint32_t cd_last_ms;
    uint32_t cd_alarm_next_ms;
    int cd_alarm_beeps;
} timer_state_t;

static timer_state_t s_tmr = {
    .tab = 0,
    .cd_preset_ms = 60000u,
    .cd_remain_ms = 60000u
};

/* Crisp 7-segment digit renderer (14x24 px) */
static void draw_seg_digit(int16_t x, int16_t y, int d, vos_color_t fg, vos_color_t dim) {
    /* bits: a(0), b(1), c(2), d(3), e(4), f(5), g(6) */
    static const uint8_t MASK[10] = {
        0x3Fu, 0x06u, 0x5Bu, 0x4Fu, 0x66u,
        0x6Du, 0x7Du, 0x07u, 0x7Fu, 0x6Fu
    };
    uint8_t m = (d >= 0 && d <= 9) ? MASK[d] : 0u;
    gfx_fill_rect((int16_t)(x + 2),  y,                10, 3, (m & 0x01u) ? fg : dim); /* a */
    gfx_fill_rect((int16_t)(x + 12), (int16_t)(y + 2),  3, 9, (m & 0x02u) ? fg : dim); /* b */
    gfx_fill_rect((int16_t)(x + 12), (int16_t)(y + 13), 3, 9, (m & 0x04u) ? fg : dim); /* c */
    gfx_fill_rect((int16_t)(x + 2),  (int16_t)(y + 21),10, 3, (m & 0x08u) ? fg : dim); /* d */
    gfx_fill_rect(x,                 (int16_t)(y + 13), 3, 9, (m & 0x10u) ? fg : dim); /* e */
    gfx_fill_rect(x,                 (int16_t)(y + 2),  3, 9, (m & 0x20u) ? fg : dim); /* f */
    gfx_fill_rect((int16_t)(x + 2),  (int16_t)(y + 11),10, 3, (m & 0x40u) ? fg : dim); /* g */
}

static void draw_big_time(int16_t x, int16_t y, uint32_t ms, bool show_tenths, const vos_theme_t *th, bool alert) {
    uint32_t total_s = ms / 1000u;
    uint32_t mins = (total_s / 60u) % 100u;
    uint32_t secs = total_s % 60u;
    uint32_t tenths = (ms / 100u) % 10u;

    vos_color_t fg = alert ? th->danger : th->accent;
    vos_color_t dim = vos_rgb(32, 36, 42);

    draw_seg_digit(x,                  y, (int)(mins / 10u), fg, dim);
    draw_seg_digit((int16_t)(x + 19),  y, (int)(mins % 10u), fg, dim);
    /* Colon */
    gfx_fill_rect((int16_t)(x + 39), (int16_t)(y + 6),  3, 3, fg);
    gfx_fill_rect((int16_t)(x + 39), (int16_t)(y + 15), 3, 3, fg);

    draw_seg_digit((int16_t)(x + 47),  y, (int)(secs / 10u), fg, dim);
    draw_seg_digit((int16_t)(x + 66),  y, (int)(secs % 10u), fg, dim);

    if (show_tenths) {
        gfx_fill_rect((int16_t)(x + 85), (int16_t)(y + 20), 3, 3, fg);
        draw_seg_digit((int16_t)(x + 92), y, (int)tenths, fg, dim);
    }
}

void app_timer_tick(void) {
    uint32_t now = hal_millis();

    if (s_tmr.sw_running) {
        uint32_t dt = now - s_tmr.sw_last_ms;
        s_tmr.sw_last_ms = now;
        s_tmr.sw_elapsed_ms += dt;
    }

    if (s_tmr.cd_running) {
        uint32_t dt = now - s_tmr.cd_last_ms;
        s_tmr.cd_last_ms = now;
        if (dt >= s_tmr.cd_remain_ms) {
            s_tmr.cd_remain_ms = 0;
            s_tmr.cd_running = false;
            s_tmr.cd_alarm = true;
            s_tmr.cd_alarm_beeps = 6;
            s_tmr.cd_alarm_next_ms = now;
            wm_mark_dirty();
        } else {
            s_tmr.cd_remain_ms -= dt;
        }
    }

    if (s_tmr.cd_alarm && s_tmr.cd_alarm_beeps > 0 && now >= s_tmr.cd_alarm_next_ms) {
        hal_beep((s_tmr.cd_alarm_beeps & 1) ? 1318 : 1046, 90);
        s_tmr.cd_alarm_beeps--;
        s_tmr.cd_alarm_next_ms = now + 260u;
        wm_mark_dirty();
    }

    /* Update Taskbar badge while countdown is active or alarming */
    if (s_tmr.cd_running) {
        uint32_t s = (s_tmr.cd_remain_ms + 999u) / 1000u;
        char b[12];
        snprintf(b, sizeof(b), "%02u:%02u", (unsigned)((s / 60u) % 100u), (unsigned)(s % 60u));
        wm_set_timer_badge(b, false);
    } else if (s_tmr.cd_alarm) {
        wm_set_timer_badge("DONE!", true);
    } else {
        wm_set_timer_badge(NULL, false);
    }
}

static void timer_toggle_start(void) {
    uint32_t now = hal_millis();
    if (s_tmr.tab == 0) {
        s_tmr.sw_running = !s_tmr.sw_running;
        s_tmr.sw_last_ms = now;
        hal_beep(s_tmr.sw_running ? 1046 : 660, 18);
    } else {
        s_tmr.cd_alarm = false;
        if (!s_tmr.cd_running && s_tmr.cd_remain_ms == 0) {
            s_tmr.cd_remain_ms = s_tmr.cd_preset_ms;
        }
        if (s_tmr.cd_remain_ms > 0) {
            s_tmr.cd_running = !s_tmr.cd_running;
            s_tmr.cd_last_ms = now;
            hal_beep(s_tmr.cd_running ? 1046 : 660, 18);
        }
    }
}

static void timer_reset(void) {
    if (s_tmr.tab == 0) {
        s_tmr.sw_running = false;
        s_tmr.sw_elapsed_ms = 0;
        s_tmr.lap_count = 0;
    } else {
        s_tmr.cd_running = false;
        s_tmr.cd_alarm = false;
        s_tmr.cd_remain_ms = s_tmr.cd_preset_ms;
    }
    hal_beep(520, 18);
}

static void timer_record_lap(void) {
    if (s_tmr.tab != 0 || s_tmr.sw_elapsed_ms == 0) return;
    if (s_tmr.lap_count < TIMER_MAX_LAPS) {
        s_tmr.laps[s_tmr.lap_count++] = s_tmr.sw_elapsed_ms;
    } else {
        for (int i = 0; i < TIMER_MAX_LAPS - 1; i++) {
            s_tmr.laps[i] = s_tmr.laps[i + 1];
        }
        s_tmr.laps[TIMER_MAX_LAPS - 1] = s_tmr.sw_elapsed_ms;
    }
    hal_beep(1318, 15);
}

static void timer_adjust_cd(int32_t delta_sec) {
    if (s_tmr.cd_running) return;
    s_tmr.cd_alarm = false;
    int32_t sec = (int32_t)(s_tmr.cd_preset_ms / 1000u) + delta_sec;
    if (sec < 5) sec = 5;
    if (sec > 5995) sec = 5995;
    s_tmr.cd_preset_ms = (uint32_t)sec * 1000u;
    s_tmr.cd_remain_ms = s_tmr.cd_preset_ms;
    hal_beep(880, 12);
}

static void timer_open(vos_window_t *win) {
    win->user_data = &s_tmr;
}

static void timer_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win;
    (void)ch;
    /* Tabs */
    gfx_button((int16_t)(cx + 4),  (int16_t)(cy + 3), 94, 16, "Stopwatch", th, s_tmr.tab == 0, s_tmr.tab == 0);
    gfx_button((int16_t)(cx + 102),(int16_t)(cy + 3), 94, 16, "Countdown", th, s_tmr.tab == 1, s_tmr.tab == 1);

    /* Big LCD display box */
    int16_t bx = (int16_t)(cx + 6);
    int16_t by = (int16_t)(cy + 24);
    int16_t bw = (int16_t)(cw - 12);
    gfx_panel_sunken(bx, by, bw, 40, th, vos_rgb(14, 18, 22));

    if (s_tmr.tab == 0) {
        draw_big_time((int16_t)(bx + (bw - 108) / 2), (int16_t)(by + 8), s_tmr.sw_elapsed_ms, true, th, false);

        /* Controls */
        gfx_button((int16_t)(cx + 6),   (int16_t)(cy + 70), 64, 18,
                   s_tmr.sw_running ? "Pause" : "Start", th, false, true);
        gfx_button((int16_t)(cx + 74),  (int16_t)(cy + 70), 54, 18, "Lap", th, false, false);
        gfx_button((int16_t)(cx + 132), (int16_t)(cy + 70), 60, 18, "Reset", th, false, false);

        /* Laps list */
        gfx_panel_sunken((int16_t)(cx + 6), (int16_t)(cy + 93), bw, 76, th, th->field_bg);
        if (s_tmr.lap_count == 0) {
            gfx_text_centered((int16_t)(cx + 6), (int16_t)(cy + 120), bw, 14, "Space:Start L:Lap R:Rst", th->text_dim);
        } else {
            for (int i = 0; i < s_tmr.lap_count; i++) {
                uint32_t ms = s_tmr.laps[i];
                uint32_t s = ms / 1000u;
                char line[32];
                snprintf(line, sizeof(line), "Lap %d   %02u:%02u.%u",
                         i + 1, (unsigned)((s / 60u) % 100u), (unsigned)(s % 60u), (unsigned)((ms / 100u) % 10u));
                gfx_text((int16_t)(cx + 14), (int16_t)(cy + 98 + i * 14), line, th->field_text);
            }
        }
    } else {
        bool flash = s_tmr.cd_alarm && (((hal_millis() / 350u) & 1u) == 0);
        draw_big_time((int16_t)(bx + (bw - 82) / 2), (int16_t)(by + 8), s_tmr.cd_remain_ms, false, th, flash);

        /* Preset adjustment buttons */
        gfx_button((int16_t)(cx + 6),   (int16_t)(cy + 70), 44, 18, "+1m",  th, false, false);
        gfx_button((int16_t)(cx + 54),  (int16_t)(cy + 70), 44, 18, "+10s", th, false, false);
        gfx_button((int16_t)(cx + 102), (int16_t)(cy + 70), 44, 18, "-10s", th, false, false);
        gfx_button((int16_t)(cx + 150), (int16_t)(cy + 70), 44, 18, "-1m",  th, false, false);

        /* Start/Reset buttons */
        gfx_button((int16_t)(cx + 6),   (int16_t)(cy + 94), 92, 20,
                   s_tmr.cd_running ? "Pause" : "Start", th, false, true);
        gfx_button((int16_t)(cx + 102), (int16_t)(cy + 94), 92, 20, "Reset", th, false, false);

        if (s_tmr.cd_alarm) {
            gfx_text_centered((int16_t)(cx + 6), (int16_t)(cy + 126), bw, 16, "TIME IS UP!", th->danger);
        } else {
            gfx_text((int16_t)(cx + 8), (int16_t)(cy + 124), "Runs in background!", th->text_dim);
            gfx_text((int16_t)(cx + 8), (int16_t)(cy + 138), "Tab:Mode  Up/Dn:+/-10s", th->text_dim);
            gfx_text((int16_t)(cx + 8), (int16_t)(cy + 152), "Space:Start   R:Reset", th->text_dim);
        }
    }
}

static void timer_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win;
    (void)cw;
    (void)ch;
    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        vos_rect_t r_t0 = { (int16_t)(cx + 4),   (int16_t)(cy + 3), 94, 16 };
        vos_rect_t r_t1 = { (int16_t)(cx + 102), (int16_t)(cy + 3), 94, 16 };
        if (vos_rect_contains(r_t0, evt->x, evt->y)) { s_tmr.tab = 0; hal_beep(880, 12); return; }
        if (vos_rect_contains(r_t1, evt->x, evt->y)) { s_tmr.tab = 1; hal_beep(880, 12); return; }

        if (s_tmr.tab == 0) {
            vos_rect_t r_go  = { (int16_t)(cx + 6),   (int16_t)(cy + 70), 64, 18 };
            vos_rect_t r_lap = { (int16_t)(cx + 74),  (int16_t)(cy + 70), 54, 18 };
            vos_rect_t r_rst = { (int16_t)(cx + 132), (int16_t)(cy + 70), 60, 18 };
            if (vos_rect_contains(r_go, evt->x, evt->y))  { timer_toggle_start(); return; }
            if (vos_rect_contains(r_lap, evt->x, evt->y)) { timer_record_lap(); return; }
            if (vos_rect_contains(r_rst, evt->x, evt->y)) { timer_reset(); return; }
        } else {
            vos_rect_t r_p1m = { (int16_t)(cx + 6),   (int16_t)(cy + 70), 44, 18 };
            vos_rect_t r_p10 = { (int16_t)(cx + 54),  (int16_t)(cy + 70), 44, 18 };
            vos_rect_t r_m10 = { (int16_t)(cx + 102), (int16_t)(cy + 70), 44, 18 };
            vos_rect_t r_m1m = { (int16_t)(cx + 150), (int16_t)(cy + 70), 44, 18 };
            vos_rect_t r_go  = { (int16_t)(cx + 6),   (int16_t)(cy + 94), 92, 20 };
            vos_rect_t r_rst = { (int16_t)(cx + 102), (int16_t)(cy + 94), 92, 20 };
            if (vos_rect_contains(r_p1m, evt->x, evt->y)) { timer_adjust_cd(60); return; }
            if (vos_rect_contains(r_p10, evt->x, evt->y)) { timer_adjust_cd(10); return; }
            if (vos_rect_contains(r_m10, evt->x, evt->y)) { timer_adjust_cd(-10); return; }
            if (vos_rect_contains(r_m1m, evt->x, evt->y)) { timer_adjust_cd(-60); return; }
            if (vos_rect_contains(r_go, evt->x, evt->y))  { timer_toggle_start(); return; }
            if (vos_rect_contains(r_rst, evt->x, evt->y)) { timer_reset(); return; }
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_TAB) {
            s_tmr.tab = 1 - s_tmr.tab;
            hal_beep(880, 12);
        } else if (evt->key == ' ' || evt->key == VOS_KEY_ENTER) {
            timer_toggle_start();
        } else if (evt->key == 'r' || evt->key == 'R') {
            timer_reset();
        } else if (evt->key == 'l' || evt->key == 'L') {
            timer_record_lap();
        } else if (s_tmr.tab == 1 && evt->key == VOS_KEY_UP) {
            timer_adjust_cd(10);
        } else if (s_tmr.tab == 1 && evt->key == VOS_KEY_DOWN) {
            timer_adjust_cd(-10);
        } else if (s_tmr.tab == 1 && evt->key == VOS_KEY_RIGHT) {
            timer_adjust_cd(60);
        } else if (s_tmr.tab == 1 && evt->key == VOS_KEY_LEFT) {
            timer_adjust_cd(-60);
        }
    }
}

static const vos_app_desc_t s_timer_app = {
    .id                = "timer",
    .name              = "Timer",
    .short_label       = "Timer",
    .category          = VOS_CAT_UTILITIES,
    .default_w         = 208,
    .default_h         = 198,
    .on_open           = timer_open,
    .on_close          = NULL,
    .on_draw           = timer_draw,
    .on_event          = timer_event,
    .continuous_redraw = true
};

const vos_app_desc_t *app_timer_desc(void) {
    return &s_timer_app;
}
