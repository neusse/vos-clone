#include "hal/hal.h"
#include "core/vos_bt_mouse.h"
#include "core/vos_net.h"

#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SIM_SCALE 2
#define SIM_PSRAM_BYTES (8u * 1024u * 1024u)

static SDL_Window   *s_window = NULL;
static SDL_Renderer *s_renderer = NULL;
static SDL_Texture  *s_texture = NULL;
static SDL_AudioDeviceID s_audio_dev = 0;

static vos_color_t s_framebuffer[VOS_SCREEN_W * VOS_SCREEN_H];
static uint8_t *s_sim_psram = NULL;
static size_t s_sim_psram_offset = 0;

static int16_t s_ptr_x = VOS_SCREEN_W / 2;
static int16_t s_ptr_y = VOS_SCREEN_H / 2;
static bool s_cursor_mode = false;
static uint8_t s_backlight = 220;
static bool s_sound_enabled = true;
static uint16_t s_last_raw_key = 0;

static uint16_t map_sdl_key(SDL_Keycode sym, uint16_t mod) {
    switch (sym) {
        case SDLK_RETURN:
        case SDLK_KP_ENTER: return VOS_KEY_ENTER;
        case SDLK_BACKSPACE: return VOS_KEY_BACKSPACE;
        case SDLK_TAB:      return VOS_KEY_TAB;
        case SDLK_ESCAPE:   return VOS_KEY_ESC;
        case SDLK_LEFT:     return VOS_KEY_LEFT;
        case SDLK_UP:       return VOS_KEY_UP;
        case SDLK_DOWN:     return VOS_KEY_DOWN;
        case SDLK_RIGHT:    return VOS_KEY_RIGHT;
        case SDLK_DELETE:   return VOS_KEY_DEL;
        case SDLK_HOME:     return VOS_KEY_HOME;
        case SDLK_END:      return VOS_KEY_END;
        case SDLK_PAGEUP:   return VOS_KEY_PGUP;
        case SDLK_PAGEDOWN: return VOS_KEY_PGDN;
        case SDLK_F1:       return VOS_KEY_F1;
        case SDLK_F2:       return VOS_KEY_F2;
        case SDLK_F3:       return VOS_KEY_F3;
        case SDLK_F4:       return VOS_KEY_F4;
        case SDLK_F5:       return VOS_KEY_F5;
        case SDLK_F6:       return VOS_KEY_F6;
        case SDLK_F7:       return VOS_KEY_F7;
        case SDLK_F8:       return VOS_KEY_F8;
        case SDLK_F9:       return VOS_KEY_F9;
        case SDLK_F10:      return VOS_KEY_F10;
        default: break;
    }

    if (sym >= 32 && sym <= 126) {
        bool shift = (mod & KMOD_SHIFT) != 0;
        if (sym >= 'a' && sym <= 'z') {
            return (uint16_t)(shift ? (sym - 'a' + 'A') : sym);
        }
        if (shift) {
            switch (sym) {
                case '1': return '!';
                case '2': return '@';
                case '3': return '#';
                case '4': return '$';
                case '5': return '%';
                case '6': return '^';
                case '7': return '&';
                case '8': return '*';
                case '9': return '(';
                case '0': return ')';
                case '-': return '_';
                case '=': return '+';
                case '[': return '{';
                case ']': return '}';
                case '\\': return '|';
                case ';': return ':';
                case '\'': return '"';
                case ',': return '<';
                case '.': return '>';
                case '/': return '?';
                case '`': return '~';
                default: break;
            }
        }
        return (uint16_t)sym;
    }
    return VOS_KEY_NONE;
}

bool hal_init(void) {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return false;
    }

    s_window = SDL_CreateWindow(
        "V OS Clone — PicoCalc Simulator (320x320)",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        VOS_SCREEN_W * SIM_SCALE, VOS_SCREEN_H * SIM_SCALE,
        SDL_WINDOW_SHOWN
    );
    if (!s_window) {
        fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return false;
    }

    s_renderer = SDL_CreateRenderer(s_window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!s_renderer) {
        s_renderer = SDL_CreateRenderer(s_window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!s_renderer) {
        fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        return false;
    }

    s_texture = SDL_CreateTexture(
        s_renderer,
        SDL_PIXELFORMAT_RGB565,
        SDL_TEXTUREACCESS_STREAMING,
        VOS_SCREEN_W, VOS_SCREEN_H
    );

    /* Hide OS cursor inside window so V OS renders its own crisp retro pointer */
    SDL_ShowCursor(SDL_DISABLE);

    /* Optional audio queue for beeps */
    SDL_AudioSpec want;
    SDL_zero(want);
    want.freq = 22050;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    s_audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, NULL, 0);
    if (s_audio_dev != 0) {
        SDL_PauseAudioDevice(s_audio_dev, 0);
    }

    /* Simulated 8 MB PSRAM buffer */
    s_sim_psram = (uint8_t *)calloc(1, SIM_PSRAM_BYTES);
    s_sim_psram_offset = 0;

    vos_bt_mouse_init();
    vos_net_init();
    memset(s_framebuffer, 0, sizeof(s_framebuffer));
    return true;
}

void hal_shutdown(void) {
    if (s_audio_dev != 0) SDL_CloseAudioDevice(s_audio_dev);
    if (s_texture) SDL_DestroyTexture(s_texture);
    if (s_renderer) SDL_DestroyRenderer(s_renderer);
    if (s_window) SDL_DestroyWindow(s_window);
    free(s_sim_psram);
    s_sim_psram = NULL;
    SDL_Quit();
}

vos_color_t *hal_framebuffer(void) {
    return s_framebuffer;
}

void hal_present(void) {
    SDL_UpdateTexture(s_texture, NULL, s_framebuffer, VOS_SCREEN_W * (int)sizeof(vos_color_t));

    /* Apply simulated backlight brightness via texture color mod */
    uint8_t mod = (uint8_t)(40u + ((uint32_t)s_backlight * 215u) / 255u);
    SDL_SetTextureColorMod(s_texture, mod, mod, mod);

    SDL_RenderClear(s_renderer);
    SDL_RenderCopy(s_renderer, s_texture, NULL, NULL);
    SDL_RenderPresent(s_renderer);
}

void hal_set_backlight(uint8_t level) {
    s_backlight = level;
}

uint8_t hal_get_backlight(void) {
    return s_backlight;
}

bool hal_poll_event(vos_event_t *evt) {
    SDL_Event se;
    while (SDL_PollEvent(&se)) {
        memset(evt, 0, sizeof(*evt));
        switch (se.type) {
            case SDL_QUIT:
                evt->type = VOS_EVT_QUIT;
                return true;

            case SDL_MOUSEMOTION:
                s_ptr_x = (int16_t)(se.motion.x / SIM_SCALE);
                s_ptr_y = (int16_t)(se.motion.y / SIM_SCALE);
                if (s_ptr_x < 0) s_ptr_x = 0;
                if (s_ptr_x >= VOS_SCREEN_W) s_ptr_x = VOS_SCREEN_W - 1;
                if (s_ptr_y < 0) s_ptr_y = 0;
                if (s_ptr_y >= VOS_SCREEN_H) s_ptr_y = VOS_SCREEN_H - 1;
                evt->type = VOS_EVT_MOUSE_MOVE;
                evt->x = s_ptr_x;
                evt->y = s_ptr_y;
                evt->button = (se.motion.state & SDL_BUTTON_LMASK) ? 1 : 0;
                return true;

            case SDL_MOUSEBUTTONDOWN:
            case SDL_MOUSEBUTTONUP:
                s_ptr_x = (int16_t)(se.button.x / SIM_SCALE);
                s_ptr_y = (int16_t)(se.button.y / SIM_SCALE);
                evt->type = (se.type == SDL_MOUSEBUTTONDOWN) ? VOS_EVT_MOUSE_DOWN : VOS_EVT_MOUSE_UP;
                evt->x = s_ptr_x;
                evt->y = s_ptr_y;
                if (se.button.button == SDL_BUTTON_LEFT) evt->button = 1;
                else if (se.button.button == SDL_BUTTON_RIGHT) evt->button = 2;
                else evt->button = 3;
                return true;

            case SDL_MOUSEWHEEL: {
                int wy = se.wheel.y;
                if (wy > 127) wy = 127;
                if (wy < -127) wy = -127;
                if (wy == 0) continue;
                evt->type = VOS_EVT_MOUSE_WHEEL;
                evt->x = s_ptr_x;
                evt->y = s_ptr_y;
                evt->wheel = (int8_t)wy;
                return true;
            }

            case SDL_KEYDOWN:
            case SDL_KEYUP: {
                uint16_t key = map_sdl_key(se.key.keysym.sym, se.key.keysym.mod);
                if (key == VOS_KEY_NONE) {
                    continue;
                }
                s_last_raw_key = key;
                if (key == VOS_KEY_F1 && se.type == SDL_KEYDOWN) {
                    s_cursor_mode = !s_cursor_mode;
                    hal_beep(s_cursor_mode ? 1046 : 659, 25);
                    continue;
                }
                evt->type = (se.type == SDL_KEYDOWN) ? VOS_EVT_KEY_DOWN : VOS_EVT_KEY_UP;
                evt->key = key;
                evt->x = s_ptr_x;
                evt->y = s_ptr_y;
                if (se.key.keysym.mod & KMOD_SHIFT) evt->mods |= 0x01u;
                if (se.key.keysym.mod & KMOD_CTRL)  evt->mods |= 0x02u;
                if (se.key.keysym.mod & KMOD_ALT)   evt->mods |= 0x04u;
                return true;
            }
            default:
                break;
        }
    }
    return false;
}

void hal_get_pointer(int16_t *x, int16_t *y, bool *cursor_mode) {
    if (x) *x = s_ptr_x;
    if (y) *y = s_ptr_y;
    if (cursor_mode) *cursor_mode = s_cursor_mode;
}

void hal_set_cursor_mode(bool enabled) {
    s_cursor_mode = enabled;
}

uint32_t hal_millis(void) {
    return SDL_GetTicks();
}

void hal_sleep_ms(uint32_t ms) {
    SDL_Delay(ms);
}

void hal_beep(uint32_t freq_hz, uint32_t duration_ms) {
    if (!s_sound_enabled || s_audio_dev == 0 || freq_hz == 0 || duration_ms == 0) {
        return;
    }
    uint32_t samples = (22050u * duration_ms) / 1000u;
    if (samples > 22050u) samples = 22050u;
    int16_t *buf = (int16_t *)malloc(samples * sizeof(int16_t));
    if (!buf) return;
    for (uint32_t i = 0; i < samples; i++) {
        double phase = (double)i * (double)freq_hz / 22050.0;
        buf[i] = (phase - floor(phase) < 0.5) ? 2800 : -2800;
    }
    SDL_QueueAudio(s_audio_dev, buf, (Uint32)(samples * sizeof(int16_t)));
    free(buf);
}

void hal_set_sound_enabled(bool enabled) {
    s_sound_enabled = enabled;
}

bool hal_get_sound_enabled(void) {
    return s_sound_enabled;
}

void hal_get_hw_info(vos_hw_info_t *info) {
    if (!info) return;
    info->platform_name    = "SDL2 Simulator (WSL2)";
    info->psram_bytes      = SIM_PSRAM_BYTES;
    info->psram_base       = s_sim_psram;
    info->battery_percent  = 87;
    info->battery_charging = true;
    info->backlight        = s_backlight;
    info->last_raw_key     = s_last_raw_key;
}

void *hal_psram_alloc(size_t bytes) {
    if (!s_sim_psram || bytes == 0) return NULL;
    size_t aligned = (bytes + 7u) & ~7u;
    if (s_sim_psram_offset + aligned > SIM_PSRAM_BYTES) return NULL;
    void *ptr = s_sim_psram + s_sim_psram_offset;
    s_sim_psram_offset += aligned;
    return ptr;
}
