#include "gui/gfx.h"
#include "gui/font8x8.h"

#include <stdlib.h>
#include <string.h>

static int16_t s_clip_x0 = 0;
static int16_t s_clip_y0 = 0;
static int16_t s_clip_x1 = VOS_SCREEN_W;
static int16_t s_clip_y1 = VOS_SCREEN_H;

void gfx_set_clip(int16_t x, int16_t y, int16_t w, int16_t h) {
    int16_t x0 = x;
    int16_t y0 = y;
    int16_t x1 = (int16_t)(x + w);
    int16_t y1 = (int16_t)(y + h);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > VOS_SCREEN_W) x1 = VOS_SCREEN_W;
    if (y1 > VOS_SCREEN_H) y1 = VOS_SCREEN_H;
    s_clip_x0 = x0;
    s_clip_y0 = y0;
    s_clip_x1 = x1;
    s_clip_y1 = y1;
}

void gfx_reset_clip(void) {
    s_clip_x0 = 0;
    s_clip_y0 = 0;
    s_clip_x1 = VOS_SCREEN_W;
    s_clip_y1 = VOS_SCREEN_H;
}

void gfx_clear(vos_color_t color) {
    vos_color_t *fb = hal_framebuffer();
    for (int i = 0; i < VOS_SCREEN_W * VOS_SCREEN_H; i++) {
        fb[i] = color;
    }
}

void gfx_pixel(int16_t x, int16_t y, vos_color_t color) {
    if (x < s_clip_x0 || x >= s_clip_x1 || y < s_clip_y0 || y >= s_clip_y1) {
        return;
    }
    hal_framebuffer()[(int)y * VOS_SCREEN_W + (int)x] = color;
}

void gfx_hline(int16_t x, int16_t y, int16_t w, vos_color_t color) {
    if (w <= 0 || y < s_clip_y0 || y >= s_clip_y1) return;
    int16_t x0 = x < s_clip_x0 ? s_clip_x0 : x;
    int16_t x1 = (x + w) > s_clip_x1 ? s_clip_x1 : (int16_t)(x + w);
    if (x0 >= x1) return;
    vos_color_t *row = hal_framebuffer() + (int)y * VOS_SCREEN_W;
    for (int16_t px = x0; px < x1; px++) {
        row[px] = color;
    }
}

void gfx_vline(int16_t x, int16_t y, int16_t h, vos_color_t color) {
    if (h <= 0 || x < s_clip_x0 || x >= s_clip_x1) return;
    int16_t y0 = y < s_clip_y0 ? s_clip_y0 : y;
    int16_t y1 = (y + h) > s_clip_y1 ? s_clip_y1 : (int16_t)(y + h);
    if (y0 >= y1) return;
    vos_color_t *fb = hal_framebuffer();
    for (int16_t py = y0; py < y1; py++) {
        fb[(int)py * VOS_SCREEN_W + x] = color;
    }
}

void gfx_fill_rect(int16_t x, int16_t y, int16_t w, int16_t h, vos_color_t color) {
    if (w <= 0 || h <= 0) return;
    int16_t x0 = x < s_clip_x0 ? s_clip_x0 : x;
    int16_t y0 = y < s_clip_y0 ? s_clip_y0 : y;
    int16_t x1 = (x + w) > s_clip_x1 ? s_clip_x1 : (int16_t)(x + w);
    int16_t y1 = (y + h) > s_clip_y1 ? s_clip_y1 : (int16_t)(y + h);
    if (x0 >= x1 || y0 >= y1) return;

    vos_color_t *fb = hal_framebuffer();
    for (int16_t py = y0; py < y1; py++) {
        vos_color_t *row = fb + (int)py * VOS_SCREEN_W;
        for (int16_t px = x0; px < x1; px++) {
            row[px] = color;
        }
    }
}

void gfx_draw_rect(int16_t x, int16_t y, int16_t w, int16_t h, vos_color_t color) {
    if (w <= 0 || h <= 0) return;
    gfx_hline(x, y, w, color);
    gfx_hline(x, (int16_t)(y + h - 1), w, color);
    gfx_vline(x, y, h, color);
    gfx_vline((int16_t)(x + w - 1), y, h, color);
}

void gfx_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, vos_color_t color) {
    int dx = abs((int)x1 - (int)x0);
    int sx = x0 < x1 ? 1 : -1;
    int dy = -abs((int)y1 - (int)y0);
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        gfx_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 = (int16_t)(x0 + sx); }
        if (e2 <= dx) { err += dx; y0 = (int16_t)(y0 + sy); }
    }
}

void gfx_panel_raised(int16_t x, int16_t y, int16_t w, int16_t h, const vos_theme_t *th, vos_color_t bg) {
    gfx_fill_rect(x, y, w, h, bg);
    gfx_hline(x, y, w, th->border_light);
    gfx_vline(x, y, h, th->border_light);
    gfx_hline(x, (int16_t)(y + h - 1), w, th->border_frame);
    gfx_vline((int16_t)(x + w - 1), y, h, th->border_frame);
    if (w > 2 && h > 2) {
        gfx_hline((int16_t)(x + 1), (int16_t)(y + h - 2), (int16_t)(w - 2), th->border_dark);
        gfx_vline((int16_t)(x + w - 2), (int16_t)(y + 1), (int16_t)(h - 2), th->border_dark);
    }
}

void gfx_panel_sunken(int16_t x, int16_t y, int16_t w, int16_t h, const vos_theme_t *th, vos_color_t bg) {
    gfx_fill_rect(x, y, w, h, bg);
    gfx_hline(x, y, w, th->border_dark);
    gfx_vline(x, y, h, th->border_dark);
    gfx_hline(x, (int16_t)(y + h - 1), w, th->border_light);
    gfx_vline((int16_t)(x + w - 1), y, h, th->border_light);
}

void gfx_button(int16_t x, int16_t y, int16_t w, int16_t h, const char *label, const vos_theme_t *th, bool pressed, bool highlight) {
    vos_color_t bg = highlight ? th->accent : th->panel_bg;
    vos_color_t fg = highlight ? th->title_text : th->text;
    if (pressed) {
        gfx_panel_sunken(x, y, w, h, th, bg);
    } else {
        gfx_panel_raised(x, y, w, h, th, bg);
    }
    if (label && label[0]) {
        int16_t off = pressed ? 1 : 0;
        gfx_text_centered((int16_t)(x + off), (int16_t)(y + off), w, h, label, fg);
    }
}

void gfx_char(int16_t x, int16_t y, char c, vos_color_t fg) {
    if (c < 32 || c > 126) c = '?';
    const uint8_t *glyph = VOS_FONT8X8[(uint8_t)(c - 32)];
    for (int row = 0; row < 8; row++) {
        uint8_t bits = glyph[row];
        if (!bits) continue;
        for (int col = 0; col < 8; col++) {
            /* Note: font8x8_basic stores LSB on left */
            if (bits & (1u << col)) {
                gfx_pixel((int16_t)(x + col), (int16_t)(y + row), fg);
            }
        }
    }
}

void gfx_text(int16_t x, int16_t y, const char *str, vos_color_t fg) {
    if (!str) return;
    int16_t cx = x;
    while (*str) {
        if (*str == '\n') {
            cx = x;
            y = (int16_t)(y + 10);
        } else {
            gfx_char(cx, y, *str, fg);
            cx = (int16_t)(cx + 8);
        }
        str++;
    }
}

void gfx_text_centered(int16_t x, int16_t y, int16_t w, int16_t h, const char *str, vos_color_t fg) {
    if (!str) return;
    int len = (int)strlen(str);
    int tw = len * 8;
    int16_t tx = (int16_t)(x + (w - tw) / 2);
    int16_t ty = (int16_t)(y + (h - 8) / 2);
    gfx_text(tx, ty, str, fg);
}

void gfx_draw_cursor(int16_t x, int16_t y, bool keyboard_cursor_mode) {
    /* 11x14 classic crisp arrow pointer (1=outline, 2=fill) */
    static const uint8_t ARROW[14][10] = {
        {1,0,0,0,0,0,0,0,0,0},
        {1,1,0,0,0,0,0,0,0,0},
        {1,2,1,0,0,0,0,0,0,0},
        {1,2,2,1,0,0,0,0,0,0},
        {1,2,2,2,1,0,0,0,0,0},
        {1,2,2,2,2,1,0,0,0,0},
        {1,2,2,2,2,2,1,0,0,0},
        {1,2,2,2,2,2,2,1,0,0},
        {1,2,2,2,2,2,2,2,1,0},
        {1,2,2,2,2,1,1,1,1,1},
        {1,2,2,1,2,1,0,0,0,0},
        {1,2,1,0,1,2,1,0,0,0},
        {1,1,0,0,1,2,1,0,0,0},
        {1,0,0,0,0,1,1,0,0,0}
    };

    vos_color_t outline = vos_rgb(0, 0, 0);
    vos_color_t fill = keyboard_cursor_mode ? vos_rgb(255, 240, 96) : vos_rgb(255, 255, 255);
    for (int r = 0; r < 14; r++) {
        for (int c = 0; c < 10; c++) {
            uint8_t v = ARROW[r][c];
            if (v == 1) gfx_pixel((int16_t)(x + c), (int16_t)(y + r), outline);
            else if (v == 2) gfx_pixel((int16_t)(x + c), (int16_t)(y + r), fill);
        }
    }
}
