#include "apps/apps.h"
#include "gui/gfx.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define BRK_ROWS 6
#define BRK_COLS 10
#define BRK_W    224
#define BRK_H    180

typedef struct {
    uint8_t bricks[BRK_ROWS][BRK_COLS];
    float pad_x;
    float pad_w;
    float ball_x, ball_y;
    float ball_vx, ball_vy;
    bool launched;
    bool paused;
    bool game_over;
    int lives;
    int score;
    int best;
    int level;
    bool key_left;
    bool key_right;
    uint32_t last_ms;
} breakout_state_t;

static breakout_state_t s_brk;
static bool s_brk_inited = false;

static void brk_reset_ball(void) {
    s_brk.launched = false;
    s_brk.ball_x = s_brk.pad_x + s_brk.pad_w * 0.5f;
    s_brk.ball_y = (float)(BRK_H - 18);
    float spd = 2.6f + 0.25f * (float)(s_brk.level - 1);
    if (spd > 4.4f) spd = 4.4f;
    s_brk.ball_vx = (s_brk.score & 1) ? -spd * 0.65f : spd * 0.65f;
    s_brk.ball_vy = -spd;
}

static void brk_fill_bricks(void) {
    for (int r = 0; r < BRK_ROWS; r++) {
        for (int c = 0; c < BRK_COLS; c++) {
            s_brk.bricks[r][c] = 1;
        }
    }
}

static void brk_new_game(void) {
    int prev_best = s_brk.best;
    memset(&s_brk, 0, sizeof(s_brk));
    s_brk.best = prev_best;
    s_brk.level = 1;
    s_brk.lives = 3;
    s_brk.pad_w = 42.0f;
    s_brk.pad_x = ((float)BRK_W - s_brk.pad_w) * 0.5f;
    brk_fill_bricks();
    brk_reset_ball();
    s_brk.last_ms = hal_millis();
    s_brk_inited = true;
}

static void brk_step(void) {
    uint32_t now = hal_millis();
    uint32_t dt = now - s_brk.last_ms;
    if (dt < 16u) return;
    if (dt > 60u) dt = 60u;
    s_brk.last_ms = now;
    if (s_brk.paused || s_brk.game_over) return;

    float scale = (float)dt / 16.6f;

    /* Paddle keyboard motion */
    float move = 3.6f * scale;
    if (s_brk.key_left)  s_brk.pad_x -= move;
    if (s_brk.key_right) s_brk.pad_x += move;
    if (s_brk.pad_x < 4.0f) s_brk.pad_x = 4.0f;
    if (s_brk.pad_x + s_brk.pad_w > (float)(BRK_W - 4)) {
        s_brk.pad_x = (float)(BRK_W - 4) - s_brk.pad_w;
    }

    if (!s_brk.launched) {
        s_brk.ball_x = s_brk.pad_x + s_brk.pad_w * 0.5f;
        s_brk.ball_y = (float)(BRK_H - 18);
        return;
    }

    /* Sub-stepped ball movement for clean brick/paddle collisions */
    const int SUBS = 2;
    float sscale = scale / (float)SUBS;
    for (int sub = 0; sub < SUBS; sub++) {
        s_brk.ball_x += s_brk.ball_vx * sscale;
        s_brk.ball_y += s_brk.ball_vy * sscale;

        /* Walls */
        if (s_brk.ball_x < 4.0f) {
            s_brk.ball_x = 4.0f;
            s_brk.ball_vx = fabsf(s_brk.ball_vx);
            hal_beep(520, 10);
        } else if (s_brk.ball_x > (float)(BRK_W - 5)) {
            s_brk.ball_x = (float)(BRK_W - 5);
            s_brk.ball_vx = -fabsf(s_brk.ball_vx);
            hal_beep(520, 10);
        }
        if (s_brk.ball_y < 4.0f) {
            s_brk.ball_y = 4.0f;
            s_brk.ball_vy = fabsf(s_brk.ball_vy);
            hal_beep(580, 10);
        }

        /* Paddle */
        float pad_y = (float)(BRK_H - 14);
        if (s_brk.ball_vy > 0.0f &&
            s_brk.ball_y + 3.0f >= pad_y && s_brk.ball_y - 3.0f <= pad_y + 6.0f &&
            s_brk.ball_x >= s_brk.pad_x - 3.0f && s_brk.ball_x <= s_brk.pad_x + s_brk.pad_w + 3.0f) {
            float hit = ((s_brk.ball_x - s_brk.pad_x) / s_brk.pad_w) * 2.0f - 1.0f;
            if (hit < -1.0f) hit = -1.0f;
            if (hit > 1.0f) hit = 1.0f;
            float spd = sqrtf(s_brk.ball_vx * s_brk.ball_vx + s_brk.ball_vy * s_brk.ball_vy);
            s_brk.ball_vx = hit * spd * 0.82f;
            s_brk.ball_vy = -sqrtf(fmaxf(1.2f, spd * spd - s_brk.ball_vx * s_brk.ball_vx));
            s_brk.ball_y = pad_y - 3.0f;
            hal_beep(880, 14);
        }

        /* Bricks */
        int bw = (BRK_W - 12) / BRK_COLS; /* 21 */
        int bh = 10;
        int left_off = (BRK_W - bw * BRK_COLS) / 2;
        int top_off = 16;
        bool hit_any = false;
        int remaining = 0;

        for (int r = 0; r < BRK_ROWS; r++) {
            for (int c = 0; c < BRK_COLS; c++) {
                if (!s_brk.bricks[r][c]) continue;
                remaining++;
                if (hit_any) continue;
                float bx = (float)(left_off + c * bw);
                float by = (float)(top_off + r * (bh + 2));
                if (s_brk.ball_x + 3.0f >= bx && s_brk.ball_x - 3.0f <= bx + (float)(bw - 2) &&
                    s_brk.ball_y + 3.0f >= by && s_brk.ball_y - 3.0f <= by + (float)bh) {
                    s_brk.bricks[r][c] = 0;
                    remaining--;
                    hit_any = true;
                    s_brk.score += (BRK_ROWS - r) * 10;
                    if (s_brk.score > s_brk.best) s_brk.best = s_brk.score;

                    float cx = bx + (float)(bw - 2) * 0.5f;
                    float cy = by + (float)bh * 0.5f;
                    float dx = fabsf(s_brk.ball_x - cx) / ((float)bw * 0.5f);
                    float dy = fabsf(s_brk.ball_y - cy) / ((float)bh * 0.5f);
                    if (dx > dy) s_brk.ball_vx = -s_brk.ball_vx;
                    else         s_brk.ball_vy = -s_brk.ball_vy;

                    hal_beep((uint32_t)(660 + (BRK_ROWS - r) * 110), 14);
                }
            }
        }

        if (remaining == 0) {
            s_brk.level++;
            s_brk.score += 200;
            if (s_brk.score > s_brk.best) s_brk.best = s_brk.score;
            brk_fill_bricks();
            brk_reset_ball();
            hal_beep(1318, 60);
            return;
        }

        /* Drain */
        if (s_brk.ball_y > (float)(BRK_H + 4)) {
            s_brk.lives--;
            hal_beep(220, 75);
            if (s_brk.lives <= 0) {
                s_brk.game_over = true;
            } else {
                brk_reset_ball();
            }
            return;
        }
    }
}

static void brk_open(vos_window_t *win) {
    if (!s_brk_inited) brk_new_game();
    s_brk.last_ms = hal_millis();
    s_brk.key_left = false;
    s_brk.key_right = false;
    win->user_data = &s_brk;
}

static void brk_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win;
    brk_step();

    /* HUD */
    char hud[48];
    snprintf(hud, sizeof(hud), "Sc:%d  Lv:%d  Lives:%d", s_brk.score, s_brk.level, s_brk.lives);
    gfx_text((int16_t)(cx + 4), (int16_t)(cy + 3), hud, th->text);
    char best_s[16];
    snprintf(best_s, sizeof(best_s), "Hi:%d", s_brk.best);
    gfx_text((int16_t)(cx + cw - 58), (int16_t)(cy + 3), best_s, th->text_dim);

    /* Centered 224x180 playfield */
    int16_t px = (int16_t)(cx + (cw - BRK_W) / 2);
    int16_t py = (int16_t)(cy + 16 + (ch - 18 - BRK_H) / 2);
    if (px < cx + 2) px = (int16_t)(cx + 2);
    if (py < cy + 16) py = (int16_t)(cy + 16);

    gfx_panel_sunken(px, py, BRK_W, BRK_H, th, vos_rgb(12, 16, 24));

    static const vos_color_t ROW_COLS[BRK_ROWS] = {
        0xF8A4, /* Red-coral */
        0xFC80, /* Orange */
        0xFFE4, /* Yellow */
        0x3EE6, /* Green */
        0x3E7F, /* Cyan */
        0xB39F  /* Violet */
    };

    int bw = (BRK_W - 12) / BRK_COLS;
    int bh = 10;
    int left_off = (BRK_W - bw * BRK_COLS) / 2;
    int top_off = 16;
    for (int r = 0; r < BRK_ROWS; r++) {
        for (int c = 0; c < BRK_COLS; c++) {
            if (!s_brk.bricks[r][c]) continue;
            int16_t bx = (int16_t)(px + left_off + c * bw);
            int16_t by = (int16_t)(py + top_off + r * (bh + 2));
            gfx_fill_rect(bx, by, (int16_t)(bw - 2), (int16_t)bh, ROW_COLS[r]);
            gfx_hline(bx, by, (int16_t)(bw - 2), vos_rgb(255, 255, 255));
        }
    }

    /* Paddle */
    int16_t pdx = (int16_t)(px + (int)s_brk.pad_x);
    int16_t pdy = (int16_t)(py + BRK_H - 14);
    gfx_fill_rect(pdx, pdy, (int16_t)s_brk.pad_w, 6, th->accent);
    gfx_hline(pdx, pdy, (int16_t)s_brk.pad_w, vos_rgb(255, 255, 255));

    /* Ball */
    gfx_fill_rect((int16_t)(px + (int)s_brk.ball_x - 3),
                  (int16_t)(py + (int)s_brk.ball_y - 3),
                  6, 6, vos_rgb(255, 250, 220));

    if (s_brk.game_over) {
        gfx_panel_raised((int16_t)(px + 42), (int16_t)(py + 70), 140, 42, th, th->panel_bg);
        gfx_text_centered((int16_t)(px + 42), (int16_t)(py + 76), 140, 12, "GAME OVER", th->danger);
        gfx_text_centered((int16_t)(px + 42), (int16_t)(py + 92), 140, 12, "Space / Click", th->text);
    } else if (s_brk.paused) {
        gfx_panel_raised((int16_t)(px + 62), (int16_t)(py + 76), 100, 26, th, th->panel_bg);
        gfx_text_centered((int16_t)(px + 62), (int16_t)(py + 82), 100, 14, "PAUSED", th->text);
    } else if (!s_brk.launched) {
        gfx_text_centered(px, (int16_t)(py + 122), BRK_W, 14, "Space/Click to Launch", vos_rgb(180, 210, 235));
    }
}

static void brk_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win;
    int16_t px = (int16_t)(cx + (cw - BRK_W) / 2);
    if (px < cx + 2) px = (int16_t)(cx + 2);
    (void)cy;
    (void)ch;

    if (evt->type == VOS_EVT_MOUSE_MOVE) {
        float target = (float)(evt->x - px) - s_brk.pad_w * 0.5f;
        if (target < 4.0f) target = 4.0f;
        if (target + s_brk.pad_w > (float)(BRK_W - 4)) target = (float)(BRK_W - 4) - s_brk.pad_w;
        s_brk.pad_x = target;
    } else if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        if (s_brk.game_over) {
            brk_new_game();
        } else if (!s_brk.launched) {
            s_brk.launched = true;
            hal_beep(1046, 20);
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_LEFT || evt->key == 'a' || evt->key == 'A') s_brk.key_left = true;
        if (evt->key == VOS_KEY_RIGHT || evt->key == 'd' || evt->key == 'D') s_brk.key_right = true;
        if (evt->key == ' ' || evt->key == VOS_KEY_ENTER) {
            if (s_brk.game_over) {
                brk_new_game();
            } else if (!s_brk.launched) {
                s_brk.launched = true;
                hal_beep(1046, 20);
            }
        } else if (evt->key == 'p' || evt->key == 'P') {
            s_brk.paused = !s_brk.paused;
        } else if (evt->key == 'r' || evt->key == 'R') {
            brk_new_game();
        }
    } else if (evt->type == VOS_EVT_KEY_UP) {
        if (evt->key == VOS_KEY_LEFT || evt->key == 'a' || evt->key == 'A') s_brk.key_left = false;
        if (evt->key == VOS_KEY_RIGHT || evt->key == 'd' || evt->key == 'D') s_brk.key_right = false;
    }
}

static const vos_app_desc_t s_breakout_app = {
    .id                = "breakout",
    .name              = "Breakout",
    .short_label       = "Break",
    .category          = VOS_CAT_GAMES,
    .default_w         = 236,
    .default_h         = 222,
    .on_open           = brk_open,
    .on_close          = NULL,
    .on_draw           = brk_draw,
    .on_event          = brk_event,
    .continuous_redraw = true
};

const vos_app_desc_t *app_breakout_desc(void) {
    return &s_breakout_app;
}
