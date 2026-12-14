/* apps/mines/main.c - Minesweeper as a standalone app ELF.
 *
 * The board model is userspace/gui/mines.h, the same portable header the
 * display server used when Minesweeper was a hosted window; this file is only
 * the client half. It owns a window through lib/app.h and paints its client
 * area with RPC calls - no framebuffer, no compositor, no server code.
 *
 * Two behaviours the hosted panel did not have:
 *   - the smiley is a real button: it reads pressed while the pointer holds
 *     it and only restarts the game when the release happens over it;
 *   - a lost game shows every mine and marks a flag that was wrong with a
 *     red cross, the way the original ends a board.
 *
 * Painting goes through the app library's silent-paint batch, so the server
 * composites once per repaint.
 */
#include "../lib/app.h"

#include "gui/input.h"
#include "gui/mines.h"

static app_t app;
static ms_t game;
static uint8_t face_down; /* smiley currently held down */

/* Letterbox offset: the board is a fixed 152x184, so a resized (or
 * maximized) window centres it on the face-grey surround. Zero whenever
 * the client is no larger than the natural one, so a shrink clips the
 * top-left exactly as it always did. */
static uint32_t ms_ox, ms_oy;

static void ms_recenter(void)
{
    ms_ox = app.cw > MS_CLIENT_W ? (app.cw - MS_CLIENT_W) / 2u : 0u;
    ms_oy = app.ch > MS_CLIENT_H ? (app.ch - MS_CLIENT_H) / 2u : 0u;
}

/* 98's digit colours, 1..8. */
static uint32_t digit_color(uint8_t n)
{
    static const uint32_t c[9] = {0u,        0x0000FFu, 0x008000u, 0xFF0000u, 0x000080u,
                                  0x800000u, 0x008080u, 0x000000u, 0x808080u};
    return n <= 8u ? c[n] : WIN98_TEXT;
}

/* Three-digit LED field: mine counter or cells left, black box behind it.
 * Always three characters wide, so the field never jitters as it changes. */
static void led(uint32_t x, uint32_t y, int value)
{
    char b[4];
    int neg = value < 0;
    if (neg)
        value = -value;
    if (value > 999)
        value = 999;
    b[0] = (char)('0' + (value / 100) % 10);
    b[1] = (char)('0' + (value / 10) % 10);
    b[2] = (char)('0' + value % 10);
    b[3] = '\0';
    if (neg)
    {
        b[0] = '-';
        b[1] = (char)('0' + (value / 10) % 10);
        b[2] = (char)('0' + value % 10);
    }
    app_fill(&app, x + ms_ox, y + ms_oy, 28u, MS_CELL, WIN98_DARK);
    app_text(&app, x + 2u + ms_ox, y + ms_oy, b, 28u, 0xFF0000u);
}

/* The mine itself: a black 8x8 blob with four spikes. */
static void draw_mine(uint32_t x, uint32_t y)
{
    app_fill(&app, x + 3u, y + 3u, 6u, 6u, WIN98_DARK);
    app_fill(&app, x + 4u, y + 2u, 4u, 8u, WIN98_DARK);
    app_fill(&app, x + 2u, y + 4u, 8u, 4u, WIN98_DARK);
    app_fill(&app, x + 5u, y + 4u, 2u, 2u, WIN98_HI);
}

/* A planted flag: red triangle on a black pole. */
static void draw_flag(uint32_t x, uint32_t y)
{
    app_fill(&app, x + 4u, y + 2u, 1u, 8u, WIN98_DARK);
    app_fill(&app, x + 2u, y + 9u, 6u, 1u, WIN98_DARK);
    app_fill(&app, x + 5u, y + 2u, 4u, 1u, WIN98_FLAG_RED);
    app_fill(&app, x + 5u, y + 3u, 3u, 1u, WIN98_FLAG_RED);
    app_fill(&app, x + 5u, y + 4u, 2u, 1u, WIN98_FLAG_RED);
    app_fill(&app, x + 5u, y + 5u, 1u, 1u, WIN98_FLAG_RED);
}

/* A red cross over a flag that did not sit on a mine. */
static void draw_cross(uint32_t x, uint32_t y)
{
    uint32_t i;
    for (i = 0; i < 8u; i++) /* bound: 8 */
    {
        app_fill(&app, x + i, y + i, 1u, 1u, 0xFF0000u);
        app_fill(&app, x + 7u - i, y + i, 1u, 1u, 0xFF0000u);
    }
}

/* The smiley: raised button, yellow face, X eyes on a loss, and the whole
 * face shifts one pixel while the pointer holds it down. */
static void paint_face(void)
{
    uint32_t x = MS_FACE_X + ms_ox, y = MS_FACE_Y + ms_oy;
    uint32_t ox = face_down ? 1u : 0u;
    uint32_t ink = WIN98_DARK;

    app_fill(&app, x, y, MS_FACE_W, MS_FACE_H, WIN98_FACE);
    app_bevel(&app, x, y, MS_FACE_W, MS_FACE_H, face_down ? 0 : 1);
    app_fill(&app, x + 4u + ox, y + 4u + ox, 12u, 12u, 0xFFFF00u);
    app_fill(&app, x + 5u + ox, y + 3u + ox, 10u, 14u, 0xFFFF00u);
    if (game.face == MS_FACE_LOSE)
    {
        app_fill(&app, x + 7u + ox, y + 7u + ox, 1u, 1u, ink);
        app_fill(&app, x + 8u + ox, y + 8u + ox, 1u, 1u, ink);
        app_fill(&app, x + 9u + ox, y + 7u + ox, 1u, 1u, ink);
        app_fill(&app, x + 12u + ox, y + 7u + ox, 1u, 1u, ink);
        app_fill(&app, x + 13u + ox, y + 8u + ox, 1u, 1u, ink);
        app_fill(&app, x + 14u + ox, y + 7u + ox, 1u, 1u, ink);
        app_fill(&app, x + 9u + ox, y + 13u + ox, 6u, 1u, ink); /* frown */
        app_fill(&app, x + 8u + ox, y + 12u + ox, 1u, 1u, ink);
        app_fill(&app, x + 15u + ox, y + 12u + ox, 1u, 1u, ink);
        return;
    }
    app_fill(&app, x + 8u + ox, y + 7u + ox, 1u, 2u, ink);
    app_fill(&app, x + 13u + ox, y + 7u + ox, 1u, 2u, ink);
    if (game.face == MS_FACE_WIN)
    {
        app_fill(&app, x + 9u + ox, y + 12u + ox, 6u, 1u, ink); /* grin */
        app_fill(&app, x + 8u + ox, y + 11u + ox, 1u, 1u, ink);
        app_fill(&app, x + 15u + ox, y + 11u + ox, 1u, 1u, ink);
    }
    else
    {
        app_fill(&app, x + 9u + ox, y + 14u + ox, 4u, 1u, ink); /* smile */
        app_fill(&app, x + 8u + ox, y + 13u + ox, 1u, 1u, ink);
        app_fill(&app, x + 13u + ox, y + 13u + ox, 1u, 1u, ink);
    }
}

static void paint_cell(int x, int y)
{
    uint32_t px = ms_cell_x(x) + ms_ox, py = ms_cell_y(y) + ms_oy;
    char num[2];

    app_fill(&app, px, py, MS_CELL, MS_CELL, WIN98_FACE);
    if (game.open[y][x])
    {
        /* A cleared cell is flat with a 1px sunken grid line. */
        app_fill(&app, px, py, MS_CELL, 1u, WIN98_SHADOW);
        app_fill(&app, px, py, 1u, MS_CELL, WIN98_SHADOW);
        if (game.mine[y][x])
            draw_mine(px + 4u, py + 4u);
        else if (game.num[y][x] != 0)
        {
            num[0] = (char)('0' + game.num[y][x]);
            num[1] = '\0';
            app_text(&app, px + 4u, py, num, MS_CELL, digit_color(game.num[y][x]));
        }
        return;
    }
    app_bevel(&app, px, py, MS_CELL, MS_CELL, 1);
    if (game.flag[y][x])
    {
        draw_flag(px + 4u, py + 4u);
        /* A flag that was not a mine gets the red cross once the game is
         * lost; the same cross marks a flag on a mine, the way 98 does. */
        if (game.over && !game.won && !game.mine[y][x])
            draw_cross(px + 4u, py + 4u);
    }
    else if (game.over && !game.won && game.mine[y][x])
        draw_mine(px + 4u, py + 4u);
}

static void paint_all(void)
{
    int x, y;
    app_fill(&app, 0, 0, app.cw, app.ch, WIN98_FACE);
    /* Header: the mine counter, the cells-left field and the smiley. The
     * right field counts cells left to clear - an app has no clock it can
     * read, so a dead "000" timer would be a lie painted on screen. */
    led(MS_COUNTER_X, MS_COUNTER_Y, ms_mines_left(&game));
    led(MS_TIMER_X, MS_TIMER_Y, (int)(MS_W * MS_H - MS_MINES) - (int)game.opened);
    paint_face();
    for (y = 0; y < MS_H; y++)     /* bound: MS_H */
        for (x = 0; x < MS_W; x++) /* bound: MS_W */
            paint_cell(x, y);
    app_sync(&app);
}

static void mouse_down(uint32_t lx, uint32_t ly, uint32_t button)
{
    if (lx < ms_ox || ly < ms_oy)
        return;
    lx -= ms_ox;
    ly -= ms_oy;
    if (button == 2u)
    {
        int cell = ms_cell_at(lx, ly);
        if (cell >= 0 && !face_down)
        {
            ms_flag(&game, cell % MS_W, cell / MS_W);
            paint_cell(cell % MS_W, cell / MS_W);
            app_sync(&app);
        }
        return;
    }
    if (button != 1u)
        return;
    if (ms_face_hit(lx, ly))
    {
        face_down = 1;
        paint_face();
        app_sync(&app);
        return;
    }
    {
        int cell = ms_cell_at(lx, ly);
        if (cell < 0)
            return;
        ms_open(&game, cell % MS_W, cell / MS_W);
        paint_all();
    }
}

static void mouse_up(uint32_t lx, uint32_t ly, uint32_t button)
{
    if (button != 1u || !face_down)
        return;
    face_down = 0;
    if (lx >= ms_ox && ly >= ms_oy && ms_face_hit(lx - ms_ox, ly - ms_oy))
    {
        ms_reset(&game);
        paint_all();
        return;
    }
    paint_face();
    app_sync(&app);
}

int app_main(void)
{
    app_event_t ev;

    if (app_open(&app, MS_CLIENT_W, MS_CLIENT_H, "Minesweeper") != 0)
        return 1;
    /* A client has no clock or RNG endpoint, so the compartment tid is the
     * only varying number available; successive games still differ because
     * the xorshift state advances across them. */
    ms_init(&game, 0x2545F491u ^ (uint32_t)app.tid);
    paint_all();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_SIZE:
            /* New client: recentre the fixed board on the surround and
             * repaint it whole (the server cleared the new surface). */
            ms_recenter();
            paint_all();
            break;
        case GUI_EV_MOUSE_DOWN:
            mouse_down(app_ev_x(&ev), app_ev_y(&ev), app_ev_button(&ev));
            break;
        case GUI_EV_MOUSE_UP:
            mouse_up(app_ev_x(&ev), app_ev_y(&ev), app_ev_button(&ev));
            break;
        case GUI_EV_KEY:
            if ((uint32_t)ev.w[3] & 0xFFFFu) /* press only */
            {
                uint32_t code = (uint32_t)ev.w[2];
                if (code == KEY_R)
                {
                    ms_reset(&game);
                    paint_all();
                }
            }
            break;
        default:
            break; /* motion/right-up do not change the board */
        }
    }
    return 0;
}
