#include "apps/apps.h"
#include "gui/gfx.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* Classic vertical arcade Pinball playfield (196 x 228) */
#define PIN_W        196
#define PIN_H        228
#define PIN_LANE_X   178   /* Divider wall separating right plunger lane */
#define PIN_BALL_R   4.5f

typedef struct {
    float x, y, r;
    int flash;
    int points;
} pin_bumper_t;

typedef struct {
    float bx, by, vx, vy;
    bool in_lane;
    float plunger;        /* 0..1 charge */
    bool plunger_held;

    /* Flippers: angle in radians */
    float lf_ang, lf_vel;
    float rf_ang, rf_vel;
    bool lf_held, rf_held;

    pin_bumper_t bumpers[3];
    bool targets[3];      /* Left wall drop targets */
    bool rollovers[3];    /* Top V-O-S rollover lanes */
    int mult;

    int balls_left;
    int score;
    int best;
    bool paused;
    bool game_over;
    uint32_t last_ms;
} pinball_state_t;

static pinball_state_t s_pin;
static bool s_pin_inited = false;

static void pin_reset_ball(void) {
    s_pin.bx = 187.0f;
    s_pin.by = (float)(PIN_H - 22);
    s_pin.vx = 0.0f;
    s_pin.vy = 0.0f;
    s_pin.in_lane = true;
    s_pin.plunger = 0.0f;
    s_pin.plunger_held = false;
}

static void pin_new_game(void) {
    int best = s_pin.best;
    memset(&s_pin, 0, sizeof(s_pin));
    s_pin.best = best;
    s_pin.balls_left = 3;
    s_pin.mult = 1;

    s_pin.bumpers[0] = (pin_bumper_t){ 68.0f,  74.0f, 13.0f, 0, 100 };
    s_pin.bumpers[1] = (pin_bumper_t){ 122.0f, 74.0f, 13.0f, 0, 100 };
    s_pin.bumpers[2] = (pin_bumper_t){ 95.0f, 114.0f, 12.0f, 0, 150 };

    s_pin.targets[0] = s_pin.targets[1] = s_pin.targets[2] = true;
    s_pin.lf_ang = 0.42f;
    s_pin.rf_ang = 3.14159265f - 0.42f;

    pin_reset_ball();
    s_pin.last_ms = hal_millis();
    s_pin_inited = true;
}

static void pin_add_score(int pts) {
    s_pin.score += pts * s_pin.mult;
    if (s_pin.score > s_pin.best) s_pin.best = s_pin.score;
}

/* Collide ball against line segment (x1,y1)-(x2,y2) with optional extra bounce & surface velocity */
static bool collide_segment(float x1, float y1, float x2, float y2,
                            float restitution, float extra_kick,
                            float surf_vx, float surf_vy) {
    float dx = x2 - x1;
    float dy = y2 - y1;
    float len2 = dx * dx + dy * dy;
    if (len2 < 0.001f) return false;
    float t = ((s_pin.bx - x1) * dx + (s_pin.by - y1) * dy) / len2;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    float cx = x1 + t * dx;
    float cy = y1 + t * dy;
    float nx = s_pin.bx - cx;
    float ny = s_pin.by - cy;
    float d2 = nx * nx + ny * ny;
    float min_d = PIN_BALL_R + 1.5f;
    if (d2 >= min_d * min_d || d2 < 0.0001f) return false;

    float d = sqrtf(d2);
    nx /= d;
    ny /= d;
    s_pin.bx = cx + nx * min_d;
    s_pin.by = cy + ny * min_d;

    float rvx = s_pin.vx - surf_vx;
    float rvy = s_pin.vy - surf_vy;
    float vn = rvx * nx + rvy * ny;
    if (vn < 0.0f) {
        s_pin.vx -= (1.0f + restitution) * vn * nx;
        s_pin.vy -= (1.0f + restitution) * vn * ny;
        if (extra_kick > 0.0f) {
            s_pin.vx += nx * extra_kick;
            s_pin.vy += ny * extra_kick;
        }
    }
    return true;
}

static void pin_step(void) {
    uint32_t now = hal_millis();
    uint32_t dt = now - s_pin.last_ms;
    if (dt < 16u) return;
    if (dt > 50u) dt = 50u;
    s_pin.last_ms = now;
    if (s_pin.paused || s_pin.game_over) return;

    for (int i = 0; i < 3; i++) {
        if (s_pin.bumpers[i].flash > 0) s_pin.bumpers[i].flash--;
    }

    /* Plunger charging */
    if (s_pin.in_lane) {
        if (s_pin.plunger_held) {
            s_pin.plunger += 0.055f;
            if (s_pin.plunger > 1.0f) s_pin.plunger = 1.0f;
        } else if (s_pin.plunger > 0.05f) {
            /* Release spring! */
            s_pin.vy = -(7.0f + s_pin.plunger * 6.5f);
            s_pin.vx = -0.35f;
            s_pin.plunger = 0.0f;
            hal_beep(520, 30);
        }
    }

    /* Flipper angular motion */
    float lf_target = s_pin.lf_held ? -0.52f : 0.44f;
    float rf_target = s_pin.rf_held ? (3.14159265f + 0.52f) : (3.14159265f - 0.44f);
    float lf_prev = s_pin.lf_ang;
    float rf_prev = s_pin.rf_ang;
    s_pin.lf_ang += (lf_target - s_pin.lf_ang) * 0.58f;
    s_pin.rf_ang += (rf_target - s_pin.rf_ang) * 0.58f;
    s_pin.lf_vel = s_pin.lf_ang - lf_prev;
    s_pin.rf_vel = s_pin.rf_ang - rf_prev;

    const int SUBS = 4;
    float h = ((float)dt / 16.6f) / (float)SUBS;

    for (int sub = 0; sub < SUBS; sub++) {
        s_pin.vy += 0.145f * h; /* Gravity */
        s_pin.bx += s_pin.vx * h;
        s_pin.by += s_pin.vy * h;

        /* Speed clamp */
        float spd = sqrtf(s_pin.vx * s_pin.vx + s_pin.vy * s_pin.vy);
        if (spd > 11.5f) {
            s_pin.vx = (s_pin.vx / spd) * 11.5f;
            s_pin.vy = (s_pin.vy / spd) * 11.5f;
        }

        /* Outer walls & top arch curve */
        if (s_pin.bx < PIN_BALL_R + 4.0f) {
            s_pin.bx = PIN_BALL_R + 4.0f;
            s_pin.vx = fabsf(s_pin.vx) * 0.78f;
        }
        if (s_pin.bx > (float)PIN_W - PIN_BALL_R - 4.0f) {
            s_pin.bx = (float)PIN_W - PIN_BALL_R - 4.0f;
            s_pin.vx = -fabsf(s_pin.vx) * 0.78f;
        }
        if (s_pin.by < PIN_BALL_R + 4.0f) {
            s_pin.by = PIN_BALL_R + 4.0f;
            s_pin.vy = fabsf(s_pin.vy) * 0.78f;
        }

        /* Top-right curve deflector (sends plunged ball cleanly into playfield) */
        collide_segment(154.0f, 4.0f, 192.0f, 38.0f, 0.85f, 0.0f, 0.0f, 0.0f);
        /* Top-left corner chamfer */
        collide_segment(4.0f, 32.0f, 34.0f, 4.0f, 0.80f, 0.0f, 0.0f, 0.0f);

        /* Plunger lane vertical divider */
        if (s_pin.by > 44.0f) {
            if (s_pin.in_lane) {
                if (s_pin.bx < (float)PIN_LANE_X + PIN_BALL_R + 1.0f) {
                    s_pin.bx = (float)PIN_LANE_X + PIN_BALL_R + 1.0f;
                    s_pin.vx = fabsf(s_pin.vx) * 0.5f;
                }
                if (s_pin.by > (float)(PIN_H - 18)) {
                    s_pin.by = (float)(PIN_H - 18);
                    s_pin.vy = 0.0f;
                    s_pin.vx = 0.0f;
                }
            } else {
                if (s_pin.bx > (float)PIN_LANE_X - PIN_BALL_R - 1.0f) {
                    s_pin.bx = (float)PIN_LANE_X - PIN_BALL_R - 1.0f;
                    s_pin.vx = -fabsf(s_pin.vx) * 0.75f;
                }
            }
        } else if (s_pin.in_lane && s_pin.bx < (float)PIN_LANE_X - 4.0f) {
            /* Exited plunger lane into active playfield! */
            s_pin.in_lane = false;
        }

        if (s_pin.in_lane) continue;

        /* Top rollover lanes (V - O - S) at y ~ 24..36 */
        if (s_pin.by >= 22.0f && s_pin.by <= 36.0f) {
            for (int i = 0; i < 3; i++) {
                float lx = 58.0f + (float)i * 34.0f;
                if (fabsf(s_pin.bx - lx) < 10.0f && !s_pin.rollovers[i]) {
                    s_pin.rollovers[i] = true;
                    pin_add_score(50);
                    hal_beep(1175, 16);
                    if (s_pin.rollovers[0] && s_pin.rollovers[1] && s_pin.rollovers[2]) {
                        if (s_pin.mult < 5) s_pin.mult++;
                        s_pin.rollovers[0] = s_pin.rollovers[1] = s_pin.rollovers[2] = false;
                        pin_add_score(250);
                        hal_beep(1568, 45);
                    }
                }
            }
        }

        /* Pop bumpers */
        for (int i = 0; i < 3; i++) {
            pin_bumper_t *bp = &s_pin.bumpers[i];
            float dx = s_pin.bx - bp->x;
            float dy = s_pin.by - bp->y;
            float d2 = dx * dx + dy * dy;
            float md = bp->r + PIN_BALL_R;
            if (d2 < md * md && d2 > 0.001f) {
                float d = sqrtf(d2);
                float nx = dx / d;
                float ny = dy / d;
                s_pin.bx = bp->x + nx * md;
                s_pin.by = bp->y + ny * md;
                s_pin.vx = nx * 5.6f;
                s_pin.vy = ny * 5.6f;
                bp->flash = 8;
                pin_add_score(bp->points);
                hal_beep((uint32_t)(880 + i * 180), 18);
            }
        }

        /* Left wall drop targets */
        for (int i = 0; i < 3; i++) {
            if (!s_pin.targets[i]) continue;
            float ty = 92.0f + (float)i * 18.0f;
            if (s_pin.bx - PIN_BALL_R <= 12.0f && fabsf(s_pin.by - ty) < 8.0f) {
                s_pin.targets[i] = false;
                s_pin.vx = fabsf(s_pin.vx) + 2.4f;
                pin_add_score(120);
                hal_beep(1046, 18);
                if (!s_pin.targets[0] && !s_pin.targets[1] && !s_pin.targets[2]) {
                    s_pin.targets[0] = s_pin.targets[1] = s_pin.targets[2] = true;
                    pin_add_score(500);
                    hal_beep(1480, 50);
                }
            }
        }

        /* Side guide rails funneling toward flippers */
        collide_segment(6.0f, 166.0f, 44.0f, 198.0f, 0.72f, 0.0f, 0.0f, 0.0f);
        collide_segment(174.0f, 166.0f, 138.0f, 198.0f, 0.72f, 0.0f, 0.0f, 0.0f);

        /* Angled slingshots */
        if (collide_segment(26.0f, 154.0f, 44.0f, 178.0f, 0.9f, 2.2f, 0.0f, 0.0f)) {
            pin_add_score(40);
            hal_beep(740, 12);
        }
        if (collide_segment(154.0f, 154.0f, 136.0f, 178.0f, 0.9f, 2.2f, 0.0f, 0.0f)) {
            pin_add_score(40);
            hal_beep(740, 12);
        }

        /* Left & Right Flippers */
        const float FLIP_LEN = 36.0f;
        float lpx = 46.0f, lpy = 200.0f;
        float ltx = lpx + cosf(s_pin.lf_ang) * FLIP_LEN;
        float lty = lpy + sinf(s_pin.lf_ang) * FLIP_LEN;
        float lsvx = -sinf(s_pin.lf_ang) * s_pin.lf_vel * 22.0f;
        float lsvy =  cosf(s_pin.lf_ang) * s_pin.lf_vel * 22.0f;
        if (collide_segment(lpx, lpy, ltx, lty, 0.72f,
                            (s_pin.lf_vel < -0.05f) ? 4.4f : 0.0f, lsvx, lsvy)) {
            if (s_pin.lf_vel < -0.05f) hal_beep(620, 12);
        }

        float rpx = 136.0f, rpy = 200.0f;
        float rtx = rpx + cosf(s_pin.rf_ang) * FLIP_LEN;
        float rty = rpy + sinf(s_pin.rf_ang) * FLIP_LEN;
        float rsvx = -sinf(s_pin.rf_ang) * s_pin.rf_vel * 22.0f;
        float rsvy =  cosf(s_pin.rf_ang) * s_pin.rf_vel * 22.0f;
        if (collide_segment(rpx, rpy, rtx, rty, 0.72f,
                            (s_pin.rf_vel > 0.05f) ? 4.4f : 0.0f, rsvx, rsvy)) {
            if (s_pin.rf_vel > 0.05f) hal_beep(620, 12);
        }

        /* Drain below flippers */
        if (s_pin.by > (float)(PIN_H + 6)) {
            s_pin.balls_left--;
            s_pin.mult = 1;
            hal_beep(190, 90);
            if (s_pin.balls_left <= 0) {
                s_pin.game_over = true;
            } else {
                pin_reset_ball();
            }
            return;
        }
    }
}

static void draw_circle_filled(int16_t cx, int16_t cy, int16_t r, vos_color_t col) {
    for (int16_t dy = -r; dy <= r; dy++) {
        int16_t span = (int16_t)sqrtf((float)(r * r - dy * dy));
        gfx_hline((int16_t)(cx - span), (int16_t)(cy + dy), (int16_t)(span * 2 + 1), col);
    }
}

static void draw_thick_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1, vos_color_t col) {
    gfx_line(x0, y0, x1, y1, col);
    gfx_line(x0, (int16_t)(y0 + 1), x1, (int16_t)(y1 + 1), col);
    gfx_line(x0, (int16_t)(y0 - 1), x1, (int16_t)(y1 - 1), col);
}

static void pin_open(vos_window_t *win) {
    if (!s_pin_inited) pin_new_game();
    s_pin.last_ms = hal_millis();
    s_pin.lf_held = s_pin.rf_held = s_pin.plunger_held = false;
    win->user_data = &s_pin;
}

static void pin_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win;
    pin_step();

    /* Compact HUD */
    char hud[48];
    snprintf(hud, sizeof(hud), "Sc:%d x%d B:%d", s_pin.score, s_pin.mult, s_pin.balls_left);
    gfx_text((int16_t)(cx + 4), (int16_t)(cy + 2), hud, th->text);
    char hi[16];
    snprintf(hi, sizeof(hi), "Hi:%d", s_pin.best);
    gfx_text((int16_t)(cx + cw - 52), (int16_t)(cy + 2), hi, th->text_dim);

    int16_t ox = (int16_t)(cx + (cw - PIN_W) / 2);
    int16_t oy = (int16_t)(cy + 14 + (ch - 16 - PIN_H) / 2);
    if (ox < cx + 2) ox = (int16_t)(cx + 2);
    if (oy < cy + 14) oy = (int16_t)(cy + 14);

    gfx_panel_sunken(ox, oy, PIN_W, PIN_H, th, vos_rgb(14, 18, 34));
    gfx_set_clip((int16_t)(ox + 2), (int16_t)(oy + 2), (int16_t)(PIN_W - 4), (int16_t)(PIN_H - 4));

    /* Top curve & corner chamfer */
    gfx_line((int16_t)(ox + 154), (int16_t)(oy + 4),  (int16_t)(ox + 192), (int16_t)(oy + 38), vos_rgb(120, 175, 235));
    gfx_line((int16_t)(ox + 4),   (int16_t)(oy + 32), (int16_t)(ox + 34),  (int16_t)(oy + 4),  vos_rgb(120, 175, 235));

    /* Plunger lane wall + spring */
    gfx_vline((int16_t)(ox + PIN_LANE_X), (int16_t)(oy + 44), (int16_t)(PIN_H - 48), vos_rgb(120, 175, 235));
    int16_t sp_y = (int16_t)(oy + PIN_H - 13 + (int)(s_pin.plunger * 9.0f));
    gfx_fill_rect((int16_t)(ox + PIN_LANE_X + 3), sp_y, 12, (int16_t)(oy + PIN_H - 2 - sp_y), vos_rgb(255, 160, 40));

    /* V-O-S rollover lanes */
    static const char *RL[3] = { "V", "O", "S" };
    for (int i = 0; i < 3; i++) {
        int16_t lx = (int16_t)(ox + 54 + i * 34);
        vos_color_t bg = s_pin.rollovers[i] ? vos_rgb(255, 210, 40) : vos_rgb(36, 46, 72);
        gfx_fill_rect(lx, (int16_t)(oy + 20), 14, 14, bg);
        gfx_text((int16_t)(lx + 3), (int16_t)(oy + 23), RL[i], s_pin.rollovers[i] ? vos_rgb(20, 20, 20) : vos_rgb(160, 180, 210));
    }

    /* Left drop targets */
    for (int i = 0; i < 3; i++) {
        int16_t ty = (int16_t)(oy + 86 + i * 18);
        vos_color_t tc = s_pin.targets[i] ? vos_rgb(255, 80, 120) : vos_rgb(45, 50, 65);
        gfx_fill_rect((int16_t)(ox + 5), ty, 5, 12, tc);
    }

    /* Pop bumpers */
    for (int i = 0; i < 3; i++) {
        const pin_bumper_t *bp = &s_pin.bumpers[i];
        vos_color_t outer = bp->flash > 0 ? vos_rgb(255, 255, 140)
                          : (i == 2 ? vos_rgb(255, 120, 50) : vos_rgb(50, 195, 255));
        draw_circle_filled((int16_t)(ox + (int)bp->x), (int16_t)(oy + (int)bp->y), (int16_t)bp->r, outer);
        draw_circle_filled((int16_t)(ox + (int)bp->x), (int16_t)(oy + (int)bp->y), (int16_t)(bp->r - 4), vos_rgb(24, 30, 56));
    }

    /* Slingshots & guide rails */
    gfx_line((int16_t)(ox + 6),   (int16_t)(oy + 166), (int16_t)(ox + 44),  (int16_t)(oy + 198), vos_rgb(150, 190, 235));
    gfx_line((int16_t)(ox + 174), (int16_t)(oy + 166), (int16_t)(ox + 138), (int16_t)(oy + 198), vos_rgb(150, 190, 235));
    draw_thick_line((int16_t)(ox + 26),  (int16_t)(oy + 154), (int16_t)(ox + 44),  (int16_t)(oy + 178), vos_rgb(255, 210, 70));
    draw_thick_line((int16_t)(ox + 154), (int16_t)(oy + 154), (int16_t)(ox + 136), (int16_t)(oy + 178), vos_rgb(255, 210, 70));

    /* Flippers */
    const float FLIP_LEN = 36.0f;
    draw_thick_line((int16_t)(ox + 46), (int16_t)(oy + 200),
                    (int16_t)(ox + 46 + (int)(cosf(s_pin.lf_ang) * FLIP_LEN)),
                    (int16_t)(oy + 200 + (int)(sinf(s_pin.lf_ang) * FLIP_LEN)),
                    vos_rgb(255, 110, 80));
    draw_thick_line((int16_t)(ox + 136), (int16_t)(oy + 200),
                    (int16_t)(ox + 136 + (int)(cosf(s_pin.rf_ang) * FLIP_LEN)),
                    (int16_t)(oy + 200 + (int)(sinf(s_pin.rf_ang) * FLIP_LEN)),
                    vos_rgb(255, 110, 80));

    /* Silver ball */
    draw_circle_filled((int16_t)(ox + (int)s_pin.bx), (int16_t)(oy + (int)s_pin.by), 4, vos_rgb(235, 242, 255));
    gfx_pixel((int16_t)(ox + (int)s_pin.bx - 1), (int16_t)(oy + (int)s_pin.by - 1), vos_rgb(255, 255, 255));

    if (s_pin.in_lane && !s_pin.game_over) {
        gfx_text_centered(ox, (int16_t)(oy + 136), PIN_LANE_X, 12, "Hold Space:Launch", vos_rgb(185, 210, 240));
        gfx_text_centered(ox, (int16_t)(oy + 148), PIN_LANE_X, 12, "L/R or Z/X:Flip", vos_rgb(140, 165, 200));
    }

    if (s_pin.game_over) {
        gfx_panel_raised((int16_t)(ox + 28), (int16_t)(oy + 88), 140, 42, th, th->panel_bg);
        gfx_text_centered((int16_t)(ox + 28), (int16_t)(oy + 94),  140, 12, "GAME OVER", th->danger);
        gfx_text_centered((int16_t)(ox + 28), (int16_t)(oy + 110), 140, 12, "Space: New Game", th->text);
    } else if (s_pin.paused) {
        gfx_panel_raised((int16_t)(ox + 48), (int16_t)(oy + 94), 100, 26, th, th->panel_bg);
        gfx_text_centered((int16_t)(ox + 48), (int16_t)(oy + 100), 100, 14, "PAUSED", th->text);
    }
    gfx_set_clip(cx, cy, cw, ch);
}

static void pin_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win;
    (void)cx;
    (void)cy;
    (void)cw;
    (void)ch;
    if (evt->type == VOS_EVT_MOUSE_DOWN) {
        if (s_pin.game_over) { pin_new_game(); return; }
        if (s_pin.in_lane && evt->button == 1) {
            s_pin.plunger_held = true;
            return;
        }
        if (evt->button == 1) s_pin.lf_held = true;
        if (evt->button == 2) s_pin.rf_held = true;
    } else if (evt->type == VOS_EVT_MOUSE_UP) {
        if (evt->button == 1) {
            s_pin.plunger_held = false;
            s_pin.lf_held = false;
        }
        if (evt->button == 2) s_pin.rf_held = false;
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == ' ' || evt->key == VOS_KEY_DOWN || evt->key == VOS_KEY_ENTER) {
            if (s_pin.game_over) { pin_new_game(); return; }
            s_pin.plunger_held = true;
        }
        if (evt->key == VOS_KEY_LEFT  || evt->key == 'z' || evt->key == 'Z' || evt->key == 'a' || evt->key == 'A') {
            s_pin.lf_held = true;
        }
        if (evt->key == VOS_KEY_RIGHT || evt->key == 'x' || evt->key == 'X' || evt->key == '/' || evt->key == 'd' || evt->key == 'D') {
            s_pin.rf_held = true;
        }
        if (evt->key == 'p' || evt->key == 'P') s_pin.paused = !s_pin.paused;
        if (evt->key == 'r' || evt->key == 'R') pin_new_game();
    } else if (evt->type == VOS_EVT_KEY_UP) {
        if (evt->key == ' ' || evt->key == VOS_KEY_DOWN || evt->key == VOS_KEY_ENTER) s_pin.plunger_held = false;
        if (evt->key == VOS_KEY_LEFT  || evt->key == 'z' || evt->key == 'Z' || evt->key == 'a' || evt->key == 'A') {
            s_pin.lf_held = false;
        }
        if (evt->key == VOS_KEY_RIGHT || evt->key == 'x' || evt->key == 'X' || evt->key == '/' || evt->key == 'd' || evt->key == 'D') {
            s_pin.rf_held = false;
        }
    }
}

static const vos_app_desc_t s_pinball_app = {
    .id                = "pinball",
    .name              = "Pinball",
    .short_label       = "Pinball",
    .category          = VOS_CAT_GAMES,
    .default_w         = 212,
    .default_h         = 268,
    .on_open           = pin_open,
    .on_close          = NULL,
    .on_draw           = pin_draw,
    .on_event          = pin_event,
    .continuous_redraw = true
};

const vos_app_desc_t *app_pinball_desc(void) {
    return &s_pinball_app;
}
