#include "apps/apps.h"
#include "gui/gfx.h"

#include <stdio.h>
#include <string.h>

#define MINES_GRID  9
#define MINES_TOTAL 10
#define CELL_PX     18

typedef struct {
    bool mine[MINES_GRID][MINES_GRID];
    bool revealed[MINES_GRID][MINES_GRID];
    bool flagged[MINES_GRID][MINES_GRID];
    uint8_t adj[MINES_GRID][MINES_GRID];
    int sel_x, sel_y;
    bool game_over;
    bool won;
    uint32_t start_ms;
    uint32_t end_ms;
    uint32_t rng_state;
} mines_state_t;

static mines_state_t s_mines;

static uint32_t mines_rand(mines_state_t *m) {
    m->rng_state = m->rng_state * 1664525u + 1013904223u;
    return m->rng_state >> 16;
}

static void mines_reset(mines_state_t *m) {
    uint32_t seed = hal_millis() ^ 0xA5A55A5Au;
    memset(m, 0, sizeof(*m));
    m->rng_state = seed ? seed : 12345u;
    m->start_ms = hal_millis();

    int placed = 0;
    while (placed < MINES_TOTAL) {
        int rx = (int)(mines_rand(m) % MINES_GRID);
        int ry = (int)(mines_rand(m) % MINES_GRID);
        if (!m->mine[ry][rx]) {
            m->mine[ry][rx] = true;
            placed++;
        }
    }

    for (int y = 0; y < MINES_GRID; y++) {
        for (int x = 0; x < MINES_GRID; x++) {
            uint8_t cnt = 0;
            for (int dy = -1; dy <= 1; dy++) {
                for (int dx = -1; dx <= 1; dx++) {
                    int nx = x + dx, ny = y + dy;
                    if (nx >= 0 && nx < MINES_GRID && ny >= 0 && ny < MINES_GRID && m->mine[ny][nx]) {
                        cnt++;
                    }
                }
            }
            m->adj[y][x] = cnt;
        }
    }
}

static void mines_check_win(mines_state_t *m) {
    int safe_left = 0;
    for (int y = 0; y < MINES_GRID; y++) {
        for (int x = 0; x < MINES_GRID; x++) {
            if (!m->mine[y][x] && !m->revealed[y][x]) safe_left++;
        }
    }
    if (safe_left == 0) {
        m->won = true;
        m->game_over = true;
        m->end_ms = hal_millis();
        hal_beep(1318, 80);
    }
}

static void mines_reveal(mines_state_t *m, int x, int y) {
    if (m->game_over || x < 0 || x >= MINES_GRID || y < 0 || y >= MINES_GRID) return;
    if (m->revealed[y][x] || m->flagged[y][x]) return;

    m->revealed[y][x] = true;
    if (m->mine[y][x]) {
        m->game_over = true;
        m->won = false;
        m->end_ms = hal_millis();
        for (int r = 0; r < MINES_GRID; r++) {
            for (int c = 0; c < MINES_GRID; c++) {
                if (m->mine[r][c]) m->revealed[r][c] = true;
            }
        }
        hal_beep(220, 120);
        return;
    }

    if (m->adj[y][x] == 0) {
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                if (dx != 0 || dy != 0) {
                    mines_reveal(m, x + dx, y + dy);
                }
            }
        }
    }
    mines_check_win(m);
}

static void mines_open(vos_window_t *win) {
    mines_reset(&s_mines);
    win->user_data = &s_mines;
}

static void mines_draw(vos_window_t *win, int16_t cx, int16_t cy, int16_t cw, int16_t ch, const vos_theme_t *th) {
    (void)ch;
    mines_state_t *m = (mines_state_t *)win->user_data;

    int flags = 0;
    for (int y = 0; y < MINES_GRID; y++) {
        for (int x = 0; x < MINES_GRID; x++) {
            if (m->flagged[y][x]) flags++;
        }
    }
    uint32_t elapsed = ((m->game_over ? m->end_ms : hal_millis()) - m->start_ms) / 1000u;

    /* Top HUD */
    char hud[24];
    snprintf(hud, sizeof(hud), "M:%2d", MINES_TOTAL - flags);
    gfx_panel_sunken((int16_t)(cx + 6), (int16_t)(cy + 4), 44, 18, th, th->field_bg);
    gfx_text_centered((int16_t)(cx + 6), (int16_t)(cy + 4), 44, 18, hud, th->danger);

    const char *btn_lbl = m->game_over ? (m->won ? "WIN!" : "BOOM") : "New";
    gfx_button((int16_t)(cx + (cw - 52) / 2), (int16_t)(cy + 4), 52, 18, btn_lbl, th, false, m->won);

    snprintf(hud, sizeof(hud), "%3us", (unsigned)(elapsed > 999u ? 999u : elapsed));
    gfx_panel_sunken((int16_t)(cx + cw - 50), (int16_t)(cy + 4), 44, 18, th, th->field_bg);
    gfx_text_centered((int16_t)(cx + cw - 50), (int16_t)(cy + 4), 44, 18, hud, th->field_text);

    /* 9x9 grid */
    int16_t gx = (int16_t)(cx + (cw - MINES_GRID * CELL_PX) / 2);
    int16_t gy = (int16_t)(cy + 26);

    static const vos_color_t NUM_COLS[9] = {
        0,
        0x001F, /* 1 blue */
        0x03E0, /* 2 green */
        0xF800, /* 3 red */
        0x0010, /* 4 navy */
        0x8000, /* 5 maroon */
        0x03EF, /* 6 teal */
        0x0000, /* 7 black */
        0x7BEF  /* 8 grey */
    };

    for (int y = 0; y < MINES_GRID; y++) {
        for (int x = 0; x < MINES_GRID; x++) {
            int16_t px = (int16_t)(gx + x * CELL_PX);
            int16_t py = (int16_t)(gy + y * CELL_PX);
            if (m->revealed[y][x]) {
                gfx_fill_rect(px, py, CELL_PX, CELL_PX, th->window_bg);
                gfx_draw_rect(px, py, CELL_PX, CELL_PX, th->border_dark);
                if (m->mine[y][x]) {
                    gfx_text_centered(px, py, CELL_PX, CELL_PX, "*", th->danger);
                } else if (m->adj[y][x] > 0) {
                    char d[2] = { (char)('0' + m->adj[y][x]), '\0' };
                    gfx_text_centered(px, py, CELL_PX, CELL_PX, d, NUM_COLS[m->adj[y][x]]);
                }
            } else {
                gfx_panel_raised(px, py, CELL_PX, CELL_PX, th, th->panel_bg);
                if (m->flagged[y][x]) {
                    gfx_text_centered(px, py, CELL_PX, CELL_PX, "F", th->danger);
                }
            }
            if (x == m->sel_x && y == m->sel_y) {
                gfx_draw_rect((int16_t)(px + 1), (int16_t)(py + 1), CELL_PX - 2, CELL_PX - 2, th->accent);
            }
        }
    }
}

static void mines_event(vos_window_t *win, const vos_event_t *evt, int16_t cx, int16_t cy, int16_t cw, int16_t ch) {
    (void)ch;
    mines_state_t *m = (mines_state_t *)win->user_data;

    if (evt->type == VOS_EVT_MOUSE_DOWN) {
        vos_rect_t r_new = { (int16_t)(cx + (cw - 52) / 2), (int16_t)(cy + 4), 52, 18 };
        if (evt->button == 1 && vos_rect_contains(r_new, evt->x, evt->y)) {
            mines_reset(m);
            hal_beep(980, 20);
            return;
        }
        int16_t gx = (int16_t)(cx + (cw - MINES_GRID * CELL_PX) / 2);
        int16_t gy = (int16_t)(cy + 26);
        int x = (evt->x - gx) / CELL_PX;
        int y = (evt->y - gy) / CELL_PX;
        if (evt->x >= gx && evt->y >= gy && x >= 0 && x < MINES_GRID && y >= 0 && y < MINES_GRID) {
            m->sel_x = x;
            m->sel_y = y;
            if (evt->button == 2) {
                if (!m->revealed[y][x] && !m->game_over) {
                    m->flagged[y][x] = !m->flagged[y][x];
                    hal_beep(740, 12);
                }
            } else if (evt->button == 1) {
                mines_reveal(m, x, y);
            }
        }
    } else if (evt->type == VOS_EVT_KEY_DOWN) {
        if (evt->key == VOS_KEY_LEFT  && m->sel_x > 0) m->sel_x--;
        if (evt->key == VOS_KEY_RIGHT && m->sel_x < MINES_GRID - 1) m->sel_x++;
        if (evt->key == VOS_KEY_UP    && m->sel_y > 0) m->sel_y--;
        if (evt->key == VOS_KEY_DOWN  && m->sel_y < MINES_GRID - 1) m->sel_y++;
        if (evt->key == VOS_KEY_ENTER || evt->key == ' ') mines_reveal(m, m->sel_x, m->sel_y);
        if (evt->key == 'f' || evt->key == 'F') {
            if (!m->revealed[m->sel_y][m->sel_x] && !m->game_over) {
                m->flagged[m->sel_y][m->sel_x] = !m->flagged[m->sel_y][m->sel_x];
                hal_beep(740, 12);
            }
        }
        if (evt->key == 'r' || evt->key == 'R') mines_reset(m);
    }
}

static const vos_app_desc_t s_mines_app = {
    .id          = "mines",
    .name        = "Mines",
    .short_label = "Mines",
    .category    = VOS_CAT_GAMES,
    .default_w   = 182,
    .default_h   = 216,
    .on_open     = mines_open,
    .on_close    = NULL,
    .on_draw     = mines_draw,
    .on_event    = mines_event
};

const vos_app_desc_t *app_mines_desc(void) {
    return &s_mines_app;
}
