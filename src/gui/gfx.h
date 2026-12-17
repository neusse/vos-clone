#ifndef VOS_GFX_H
#define VOS_GFX_H

#include "hal/hal.h"
#include "gui/theme.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int16_t x, y, w, h;
} vos_rect_t;

static inline bool vos_rect_contains(vos_rect_t r, int16_t px, int16_t py) {
    return px >= r.x && px < (r.x + r.w) && py >= r.y && py < (r.y + r.h);
}

void gfx_set_clip(int16_t x, int16_t y, int16_t w, int16_t h);
void gfx_reset_clip(void);

void gfx_clear(vos_color_t color);
void gfx_pixel(int16_t x, int16_t y, vos_color_t color);
void gfx_hline(int16_t x, int16_t y, int16_t w, vos_color_t color);
void gfx_vline(int16_t x, int16_t y, int16_t h, vos_color_t color);
void gfx_fill_rect(int16_t x, int16_t y, int16_t w, int16_t h, vos_color_t color);
void gfx_draw_rect(int16_t x, int16_t y, int16_t w, int16_t h, vos_color_t color);
void gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, vos_color_t color);

void gfx_panel_raised(int16_t x, int16_t y, int16_t w, int16_t h, const vos_theme_t *th, vos_color_t bg);
void gfx_panel_sunken(int16_t x, int16_t y, int16_t w, int16_t h, const vos_theme_t *th, vos_color_t bg);
void gfx_button(int16_t x, int16_t y, int16_t w, int16_t h, const char *label, const vos_theme_t *th, bool pressed, bool highlight);

void gfx_char(int16_t x, int16_t y, char c, vos_color_t fg);
void gfx_text(int16_t x, int16_t y, const char *str, vos_color_t fg);
void gfx_text_centered(int16_t x, int16_t y, int16_t w, int16_t h, const char *str, vos_color_t fg);
void gfx_draw_cursor(int16_t x, int16_t y, bool keyboard_cursor_mode);

#endif /* VOS_GFX_H */
