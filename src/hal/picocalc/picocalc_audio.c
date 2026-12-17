#include "picocalc_pins.h"
#include "pico/stdlib.h"
#include "hardware/pwm.h"
#include "hardware/clocks.h"

#include <stdbool.h>
#include <stdint.h>

static uint s_slice_l = 0;
static uint s_slice_r = 0;
static uint s_chan_l = 0;
static uint s_chan_r = 0;
static bool s_sound_enabled = true;
static absolute_time_t s_beep_end;
static bool s_beeping = false;

void picocalc_audio_init(void) {
    gpio_set_function(PICOCALC_AUDIO_L_PIN, GPIO_FUNC_PWM);
    gpio_set_function(PICOCALC_AUDIO_R_PIN, GPIO_FUNC_PWM);

    s_slice_l = pwm_gpio_to_slice_num(PICOCALC_AUDIO_L_PIN);
    s_slice_r = pwm_gpio_to_slice_num(PICOCALC_AUDIO_R_PIN);
    s_chan_l  = pwm_gpio_to_channel(PICOCALC_AUDIO_L_PIN);
    s_chan_r  = pwm_gpio_to_channel(PICOCALC_AUDIO_R_PIN);

    pwm_set_enabled(s_slice_l, false);
    pwm_set_enabled(s_slice_r, false);
    s_beeping = false;
}

void picocalc_audio_set_enabled(bool enabled) {
    s_sound_enabled = enabled;
    if (!enabled && s_beeping) {
        pwm_set_chan_level(s_slice_l, s_chan_l, 0);
        pwm_set_chan_level(s_slice_r, s_chan_r, 0);
        pwm_set_enabled(s_slice_l, false);
        pwm_set_enabled(s_slice_r, false);
        s_beeping = false;
    }
}

bool picocalc_audio_get_enabled(void) {
    return s_sound_enabled;
}

void picocalc_audio_beep(uint32_t freq_hz, uint32_t duration_ms) {
    if (!s_sound_enabled || freq_hz == 0 || duration_ms == 0) {
        return;
    }

    /* Configure 1 MHz PWM tick clock -> wrap = 1_000_000 / freq_hz */
    uint32_t sys_hz = clock_get_hz(clk_sys);
    float clkdiv = (float)sys_hz / 1000000.0f;
    uint32_t wrap = 1000000u / freq_hz;
    if (wrap < 10u) wrap = 10u;
    if (wrap > 65535u) wrap = 65535u;
    uint16_t level = (uint16_t)(wrap / 8u); /* Moderate comfortable volume */

    pwm_set_clkdiv(s_slice_l, clkdiv);
    pwm_set_wrap(s_slice_l, (uint16_t)wrap);
    pwm_set_chan_level(s_slice_l, s_chan_l, level);
    pwm_set_enabled(s_slice_l, true);

    if (s_slice_r != s_slice_l) {
        pwm_set_clkdiv(s_slice_r, clkdiv);
        pwm_set_wrap(s_slice_r, (uint16_t)wrap);
    }
    pwm_set_chan_level(s_slice_r, s_chan_r, level);
    pwm_set_enabled(s_slice_r, true);

    s_beep_end = make_timeout_time_ms(duration_ms);
    s_beeping = true;
}

void picocalc_audio_poll(void) {
    if (s_beeping && time_reached(s_beep_end)) {
        pwm_set_chan_level(s_slice_l, s_chan_l, 0);
        pwm_set_chan_level(s_slice_r, s_chan_r, 0);
        pwm_set_enabled(s_slice_l, false);
        pwm_set_enabled(s_slice_r, false);
        s_beeping = false;
    }
}
