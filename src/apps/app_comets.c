#include "apps/apps.h"
#include "gui/gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CMT_W           236
#define CMT_H           188
#define CMT_MAX_BULLETS 6
#define CMT_MAX_ROCKS   24
#define CMT_PI          3.14159265f

typedef struct {
    bool active;
    float x, y, vx, vy;
    int life;
} cmt_bullet_t;

typedef struct {
    bool active;
    float x, y, vx, vy;
    float angle, spin;
    int size; /* 3 = large, 2 = med, 1 = small */
    float radius;
    uint32_t seed;
} cmt_rock_t;

typedef struct {
    float sx, sy, svx, svy, sangle;
    int invuln_frames;
    int lives;
    int score;
    int best;
    int wave;
    bool paused;
    bool game_over;

    bool k_left, k_right, k_up;
    uint32_t last_ms;
    uint32_t rng;

    cmt_bullet_t bullets[CMT_MAX_BULLETS];
    cmt_rock_t   rocks[CMT_MAX_ROCKS];
} comets_state_t;

static comets_state_t s_cmt;
static bool s_cmt_inited = false;

static uint32_t cmt_rand(void) {
    s_cmt.rng = s_cmt.rng * 1664525u + 1013904223u;
    return s_cmt.rng;
}

static float cmt_randf(float lo, float hi) {
    float t = (float)(cmt_rand() & 0xFFFFu) / 65535.0f;
    return lo + t * (hi - lo);
}

static void cmt_spawn_rock(float x, float y, int size) {
    for (int i = 0; i < CMT_MAX_ROCKS; i++) {
        if (s_cmt.rocks[i].active) continue;
        cmt_rock_t *r = &s_cmt.rocks[i];
        r->active = true;
        r->x = x;
        r->y = y;
        r->size = size;
        r->radius = (size == 3) ? 16.0f : ((size == 2) ? 10.0f : 6.0f);
        float a = cmt_randf(0.0f, 2.0f * CMT_PI);
        float spd = (size == 3) ? cmt_randf(0.55f, 1.15f)
                  : ((size == 2) ? cmt_randf(0.95f, 1.75f) : cmt_randf(1.3f, 2.3f));
        spd += 0.12f * (float)(s_cmt.wave - 1);
        r->vx = cosf(a) * spd;
        r->vy = sinf(a) * spd;
        r->angle = cmt_randf(0.0f, 2.0f * CMT_PI);
        r->spin = cmt_randf(-0.07f, 0.07f);
        r->seed = cmt_rand();
        return;
    }
}

static void cmt_spawn_wave(int wave) {
    memset(s_cmt.rocks, 0, sizeof(s_cmt.rocks));
    int count = 3 + wave;
    if (count > 8) count = 8;
    for (int i = 0; i < count; i++) {
        float x, y;
        do {
            x = cmt_randf(10.0f, (float)(CMT_W - 10));
            y = cmt_randf(10.0f, (float)(CMT_H - 10));
        } while (fabsf(x - s_cmt.sx) < 52.0f && fabsf(y - s_cmt.sy) < 52.0f);
        cmt_spawn_rock(x, y, 3);
    }
}

static void cmt_reset_ship(void) {
    s_cmt.sx = (float)CMT_W * 0.5f;
    s_cmt.sy = (float)CMT_H * 0.5f;
    s_cmt.svx = 0.0f;
    s_cmt.svy = 0.0f;
    s_cmt.sangle = -CMT_PI * 0.5f;
    s_cmt.invuln_frames = 70;
}

static void cmt_new_game(void) {
    int best = s_cmt.best;
    memset(&s_cmt, 0, sizeof(s_cmt));
    s_cmt.best = best;
    s_cmt.rng = hal_millis() ^ 0x5A3C91E7u;
    s_cmt.lives = 3;
    s_cmt.wave = 1;
    cmt_reset_ship();
    cmt_spawn_wave(1);
    s_cmt.last_ms = hal_millis();
    s_cmt_inited = true;
}

static void cmt_fire(void) {
    if (s_cmt.game_over) {
        cmt_new_game();
        return;
    }
    if (s_cmt.paused) return;
    for (int i = 0; i < CMT_MAX_BULLETS; i++) {
        if (!s_cmt.bullets[i].active) {
            cmt_bullet_t *b = &s_cmt.bullets[i];
            b->active = true;
            float ca = cosf(s_cmt.sangle);
            float sa = sinf(s_cmt.sangle);
            b->x = s_cmt.sx + ca * 9.0f;
            b->y = s_cmt.sy + sa * 9.0f;
            b->vx = s_cmt.svx + ca * 4.6f;
            b->vy = s_cmt.svy + sa * 4.6f;
            b->life = 42;
            hal_beep(1240, 12);
            return;
        }
    }
}

static float wrapf_val(float v, float max_v) {
    while (v < 0.0f) v += max_v;
    while (v >= max_v) v -= max_v;
    return v;
}

static void cmt_step(void) {
    uint32_t now = hal_millis();
    uint32_t dt = now - s_cmt.last_ms;
    if (dt < 20u) return;
    if (dt > 60u) dt = 60u;
    s_cmt.last_ms = now;
    if (s_cmt.paused || s_cmt.game_over) return;

    float sc = (float)dt / 22.0f;

    /* Ship controls */
    if (s_cmt.k_left)  s_cmt.sangle -= 0.12f * sc;
    if (s_cmt.k_right) s_cmt.sangle += 0.12f * sc;
    if (s_cmt.k_up) {
        s_cmt.svx += cosf(s_cmt.sangle) * 0.22f * sc;
        s_cmt.svy += sinf(s_cmt.sangle) * 0.22f * sc;
        float spd = sqrtf(s_cmt.svx * s_cmt.svx + s_cmt.svy * s_cmt.svy);
        if (spd > 4.2f) {
            s_cmt.svx = (s_cmt.svx / spd) * 4.2f;
            s_cmt.svy = (s_cmt.svy / spd) * 4.2f;
        }
    }
    s_cmt.svx *= 0.985f;
    s_cmt.svy *= 0.985f;
    s_cmt.sx = wrapf_val(s_cmt.sx + s_cmt.svx * sc, (float)CMT_W);
    s_cmt.sy = wrapf_val(s_cmt.sy + s_cmt.svy * sc, (float)CMT_H);
    if (s_cmt.invuln_frames > 0) s_cmt.invuln_frames--;

    /* Bullets */
    for (int i = 0; i < CMT_MAX_BULLETS; i++) {
        cmt_bullet_t *b = &s_cmt.bullets[i];
        if (!b->active) continue;
        b->x = wrapf_val(b->x + b->vx * sc, (float)CMT_W);
        b->y = wrapf_val(b->y + b->vy * sc, (float)CMT_H);
        b->life--;
        if (b->life <= 0) b->active = false;
    }

    /* Rocks + Collisions */
    int alive_rocks = 0;
    for (int i = 0; i < CMT_MAX_ROCKS; i++) {
        cmt_rock_t *r = &s_cmt.rocks[i];
        if (!r->active) continue;
        r->x = wrapf_val(r->x + r->vx * sc, (float)CMT_W);
        r->y = wrapf_val(r->y + r->vy * sc, (float)CMT_H);
        r->angle += r->spin * sc;

        /* Bullet hits */
        bool hit = false;
        for (int bi = 0; bi < CMT_MAX_BULLETS; bi++) {
            cmt_bullet_t *b = &s_cmt.bullets[bi];
            if (!b->active) continue;
            float dx = b->x - r->x;
            float dy = b->y - r->y;
            if (dx * dx + dy * dy <= (r->radius + 2.0f) * (r->radius + 2.0f)) {
                b->active = false;
                hit = true;
                break;
            }
        }
        if (hit) {
            r->active = false;
            int pts = (r->size == 3) ? 20 : ((r->size == 2) ? 50 : 100);
            s_cmt.score += pts;
            if (s_cmt.score > s_cmt.best) s_cmt.best = s_cmt.score;
            hal_beep((uint32_t)(280 + (4 - r->size) * 140), 22);
            if (r->size > 1) {
                cmt_spawn_rock(r->x, r->y, r->size - 1);
                cmt_spawn_rock(r->x, r->y, r->size - 1);
            }
            continue;
        }

        alive_rocks++;

        /* Ship collision */
        if (s_cmt.invuln_frames == 0) {
            float dx = s_cmt.sx - r->x;
            float dy = s_cmt.sy - r->y;
            float cr = r->radius + 5.0f;
            if (dx * dx + dy * dy <= cr * cr) {
                s_cmt.lives--;
                hal_beep(160, 110);
                if (s_cmt.lives <= 0) {
                    s_cmt.game_over = true;
                    return;
                }
                cmt_reset_ship();
            }
        }
    }

    if (alive_rocks == 0) {
        s_cmt.wave++;
        s_cmt.score += 150;
        if (s_cmt.score > s_cmt.best) s_cmt.best = s_cmt.score;
        cmt_spawn_wave(s_cmt.wave);
        hal_beep(1046, 55);
    }
}

static void draw_rock_poly(int16_t ox, int16_t oy, const cmt_rock_t *r, vos_color_t col) {
    const int N = 8;
    int16_t vx[8], vy[8];
    for (int i = 0; i < N; i++) {
        float a = r->angle + (float)i * (2.0f * CMT_PI / (float)N);
        uint32_t h = (r->seed >> ((i * 3) % 24)) & 7u;
        float rad = r->radius * (0.76f + 0.05f * (float)h);
        vx[i] = (int16_t)(ox + (int)(r->x + cosf(a) * rad));
        vy[i] = (int16_t)(oy + (int)(r->y + sinf(a) * rad));
    }
    for (int i = 0; i < N; i++) {
        int j = (i + 1) % N;
        gfx_line(vx[i], vy[i], vx[j], vy[j], col);
    }
}

static void cmt_open(vos_window_t *win) {
    if (!s_cmt_inited) cmt_new_game();
    s_cmt.last_ms = hal_millis();
    s_cmt.k_left = s_cmt.k_right = s_cmt.k_up = false;
    win->user_data = &s_cmt;
}

static void cmt_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)win;
    cmt_step();

    char hud[48];
    snprintf(hud, sizeof(hud), "Sc:%d  Wv:%d  Ship:%d", s_cmt.score, s_cmt.wave, s_cmt.lives);
    gfx_text((int16_t)(cx + 4), (int16_t)(cy + 3), hud, th->text);
    char hi[16];
    snprintf(hi, sizeof(hi), "Hi:%d", s_cmt.best);
    gfx_text((int16_t)(cx + cw - 54), (int16_t)(cy + 3), hi, th->text_dim);

    int16_t ox = (int16_t)(cx + (cw - CMT_W) / 2);
    int16_t oy = (int16_t)(cy + 16 + (ch - 18 - CMT_H) / 2);
    if (ox < cx + 2) ox = (int16_t)(cx + 2);
    if (oy < cy + 16) oy = (int16_t)(cy + 16);

    gfx_panel_sunken(ox, oy, CMT_W, CMT_H, th, vos_rgb(8, 10, 18));
    gfx_set_clip((int16_t)(ox + 2), (int16_t)(oy + 2), (int16_t)(CMT_W - 4), (int16_t)(CMT_H - 4));

    /* Subtle starfield */
    for (int i = 0; i < 18; i++) {
        int16_t sx = (int16_t)(ox + 8 + ((i * 53 + 17) % (CMT_W - 16)));
        int16_t sy = (int16_t)(oy + 8 + ((i * 37 + 29) % (CMT_H - 16)));
        gfx_pixel(sx, sy, vos_rgb(70, 82, 108));
    }

    /* Rocks */
    for (int i = 0; i < CMT_MAX_ROCKS; i++) {
        if (!s_cmt.rocks[i].active) continue;
        vos_color_t rc = (s_cmt.rocks[i].size == 3) ? vos_rgb(175, 195, 225)
                       : ((s_cmt.rocks[i].size == 2) ? vos_rgb(245, 195, 110) : vos_rgb(255, 120, 100));
        draw_rock_poly(ox, oy, &s_cmt.rocks[i], rc);
    }

    /* Bullets */
    for (int i = 0; i < CMT_MAX_BULLETS; i++) {
        if (!s_cmt.bullets[i].active) continue;
        gfx_fill_rect((int16_t)(ox + (int)s_cmt.bullets[i].x - 1),
                      (int16_t)(oy + (int)s_cmt.bullets[i].y - 1),
                      3, 3, vos_rgb(255, 240, 100));
    }

    /* Ship */
    if (!s_cmt.game_over && (s_cmt.invuln_frames == 0 || ((s_cmt.invuln_frames / 4) & 1) == 0)) {
        float ca = cosf(s_cmt.sangle), sa = sinf(s_cmt.sangle);
        float cl = cosf(s_cmt.sangle + 2.4f), sl = sinf(s_cmt.sangle + 2.4f);
        float cr = cosf(s_cmt.sangle - 2.4f), sr = sinf(s_cmt.sangle - 2.4f);

        int16_t p0x = (int16_t)(ox + (int)(s_cmt.sx + ca * 9.0f));
        int16_t p0y = (int16_t)(oy + (int)(s_cmt.sy + sa * 9.0f));
        int16_t p1x = (int16_t)(ox + (int)(s_cmt.sx + cl * 7.5f));
        int16_t p1y = (int16_t)(oy + (int)(s_cmt.sy + sl * 7.5f));
        int16_t p2x = (int16_t)(ox + (int)(s_cmt.sx + cr * 7.5f));
        int16_t p2y = (int16_t)(oy + (int)(s_cmt.sy + sr * 7.5f));

        gfx_line(p0x, p0y, p1x, p1y, vos_rgb(100, 255, 190));
        gfx_line(p0x, p0y, p2x, p2y, vos_rgb(100, 255, 190));
        gfx_line(p1x, p1y, p2x, p2y, vos_rgb(60, 190, 140));

        if (s_cmt.k_up) {
            int16_t fx = (int16_t)(ox + (int)(s_cmt.sx - ca * 9.0f));
            int16_t fy = (int16_t)(oy + (int)(s_cmt.sy - sa * 9.0f));
            gfx_line(p1x, p1y, fx, fy, vos_rgb(255, 150, 40));
            gfx_line(p2x, p2y, fx, fy, vos_rgb(255, 150, 40));
        }
    }

    if (s_cmt.game_over) {
        gfx_panel_raised((int16_t)(ox + 48), (int16_t)(oy + 72), 140, 42, th, th->panel_bg);
        gfx_text_centered((int16_t)(ox + 48), (int16_t)(oy + 78), 140, 12, "GAME OVER", th->danger);
        gfx_text_centered((int16_t)(ox + 48), (int16_t)(oy + 94), 140, 12, "Space: Restart", th->text);
    } else if (s_cmt.paused) {
        gfx_panel_raised((int16_t)(ox + 68), (int16_t)(oy + 78), 100, 26, th, th->panel_bg);
        gfx_text_centered((int16_t)(ox + 68), (int16_t)(oy + 84), 100, 14, "PAUSED", th->text);
    }
    gfx_set_clip(cx, cy, cw, ch);
}

static void cmt_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)win;
    (void)cx;
    (void)cy;
    (void)cw;
    (void)ch;
    if (evt->type == VOS_EVT_MOUSE_DOWN && evt->button == 1) {
        cmt_fire();
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_LEFT  || evt->key == 'a' || evt->key == 'A') s_cmt.k_left = true;
        if (evt->key == VOS_KEY_RIGHT || evt->key == 'd' || evt->key == 'D') s_cmt.k_right = true;
        if (evt->key == VOS_KEY_UP    || evt->key == 'w' || evt->key == 'W') s_cmt.k_up = true;
        if (evt->key == ' ' || evt->key == VOS_KEY_ENTER) cmt_fire();
        if (evt->key == 'p' || evt->key == 'P') s_cmt.paused = !s_cmt.paused;
        if (evt->key == 'r' || evt->key == 'R') cmt_new_game();
    } else if (evt->type == VOS_EVT_KEY_UP) {
        if (evt->key == VOS_KEY_LEFT  || evt->key == 'a' || evt->key == 'A') s_cmt.k_left = false;
        if (evt->key == VOS_KEY_RIGHT || evt->key == 'd' || evt->key == 'D') s_cmt.k_right = false;
        if (evt->key == VOS_KEY_UP    || evt->key == 'w' || evt->key == 'W') s_cmt.k_up = false;
    }
}

static const vos_app_desc_t s_comets_app = {
    .id                = "comets",
    .name              = "Comets",
    .short_label       = "Comets",
    .category          = VOS_CAT_GAMES,
    .default_w         = 248,
    .default_h         = 230,
    .on_open           = cmt_open,
    .on_close          = NULL,
    .on_draw           = cmt_draw,
    .on_event          = cmt_event,
    .continuous_redraw = true
};

const vos_app_desc_t *app_comets_desc(void) {
    return &s_comets_app;
}
