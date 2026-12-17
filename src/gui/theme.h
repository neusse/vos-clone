#ifndef VOS_THEME_H
#define VOS_THEME_H

#include "hal/hal.h"

typedef struct {
    const char *name;
    vos_color_t desktop_bg;
    vos_color_t desktop_grid;
    vos_color_t window_bg;
    vos_color_t panel_bg;
    vos_color_t border_light;
    vos_color_t border_dark;
    vos_color_t border_frame;
    vos_color_t title_active;
    vos_color_t title_inactive;
    vos_color_t title_text;
    vos_color_t text;
    vos_color_t text_dim;
    vos_color_t accent;
    vos_color_t danger;
    vos_color_t field_bg;
    vos_color_t field_text;
} vos_theme_t;

#define VOS_THEME_COUNT 4

static inline vos_theme_t vos_get_theme_preset(int idx) {
    vos_theme_t t;
    switch (idx) {
        case 1: /* Modern Dark */
            t.name           = "Modern Dark";
            t.desktop_bg     = vos_rgb(20, 26, 36);
            t.desktop_grid   = vos_rgb(28, 36, 50);
            t.window_bg      = vos_rgb(38, 43, 54);
            t.panel_bg       = vos_rgb(48, 54, 68);
            t.border_light   = vos_rgb(80, 90, 110);
            t.border_dark    = vos_rgb(22, 26, 34);
            t.border_frame   = vos_rgb(12, 15, 20);
            t.title_active   = vos_rgb(45, 115, 210);
            t.title_inactive = vos_rgb(60, 66, 80);
            t.title_text     = vos_rgb(245, 248, 255);
            t.text           = vos_rgb(230, 236, 245);
            t.text_dim       = vos_rgb(145, 158, 180);
            t.accent         = vos_rgb(70, 165, 255);
            t.danger         = vos_rgb(220, 75, 75);
            t.field_bg       = vos_rgb(24, 28, 36);
            t.field_text     = vos_rgb(235, 242, 250);
            break;

        case 2: /* Ocean Blue */
            t.name           = "Ocean Blue";
            t.desktop_bg     = vos_rgb(14, 58, 92);
            t.desktop_grid   = vos_rgb(18, 72, 112);
            t.window_bg      = vos_rgb(212, 224, 236);
            t.panel_bg       = vos_rgb(196, 212, 228);
            t.border_light   = vos_rgb(244, 248, 255);
            t.border_dark    = vos_rgb(102, 126, 150);
            t.border_frame   = vos_rgb(30, 48, 70);
            t.title_active   = vos_rgb(20, 96, 168);
            t.title_inactive = vos_rgb(112, 134, 156);
            t.title_text     = vos_rgb(255, 255, 255);
            t.text           = vos_rgb(20, 32, 46);
            t.text_dim       = vos_rgb(88, 106, 126);
            t.accent         = vos_rgb(18, 120, 198);
            t.danger         = vos_rgb(200, 56, 56);
            t.field_bg       = vos_rgb(248, 252, 255);
            t.field_text     = vos_rgb(16, 28, 42);
            break;

        case 3: /* Amber Terminal */
            t.name           = "Amber CRT";
            t.desktop_bg     = vos_rgb(20, 14, 6);
            t.desktop_grid   = vos_rgb(34, 22, 8);
            t.window_bg      = vos_rgb(36, 24, 10);
            t.panel_bg       = vos_rgb(52, 34, 14);
            t.border_light   = vos_rgb(156, 104, 34);
            t.border_dark    = vos_rgb(18, 12, 4);
            t.border_frame   = vos_rgb(240, 168, 48);
            t.title_active   = vos_rgb(188, 116, 18);
            t.title_inactive = vos_rgb(76, 50, 18);
            t.title_text     = vos_rgb(255, 236, 190);
            t.text           = vos_rgb(255, 196, 76);
            t.text_dim       = vos_rgb(176, 124, 44);
            t.accent         = vos_rgb(255, 178, 44);
            t.danger         = vos_rgb(255, 92, 52);
            t.field_bg       = vos_rgb(18, 12, 4);
            t.field_text     = vos_rgb(255, 206, 96);
            break;

        case 0:
        default: /* Retro Grey (Classic V OS / Win95 look) */
            t.name           = "Retro Grey";
            t.desktop_bg     = vos_rgb(0, 124, 124);
            t.desktop_grid   = vos_rgb(0, 112, 112);
            t.window_bg      = vos_rgb(198, 198, 198);
            t.panel_bg       = vos_rgb(192, 192, 192);
            t.border_light   = vos_rgb(248, 248, 248);
            t.border_dark    = vos_rgb(112, 112, 112);
            t.border_frame   = vos_rgb(24, 24, 24);
            t.title_active   = vos_rgb(0, 32, 136);
            t.title_inactive = vos_rgb(128, 128, 128);
            t.title_text     = vos_rgb(255, 255, 255);
            t.text           = vos_rgb(16, 16, 16);
            t.text_dim       = vos_rgb(96, 96, 96);
            t.accent         = vos_rgb(0, 64, 168);
            t.danger         = vos_rgb(192, 32, 32);
            t.field_bg       = vos_rgb(252, 252, 252);
            t.field_text     = vos_rgb(16, 16, 16);
            break;
    }
    return t;
}

#endif /* VOS_THEME_H */
