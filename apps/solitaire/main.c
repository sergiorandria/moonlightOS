/* apps/solitaire/main.c - Klondike Solitaire as a standalone app ELF.
 *
 * The rules are userspace/gui/solitaire.h, the same host-tested model the
 * display server used when this was a hosted window; this file is the client
 * half. It owns the window, paints the felt, the card faces and the win
 * banner with the client primitives, and reads presses and keys from its own
 * endpoint. The card colours and the 7x8 suit marks are shared with the
 * server's fallback panel through the same header, so a card cannot look
 * like one thing in the app and another in the fallback.
 *
 * Two things the hosted panel did not have: a visible New Deal button (the
 * keyboard's N still works) and a move counter on the felt. Both are drawn
 * from the model's own fields, never from a second copy of the game.
 */
#include "../lib/app.h"

#include "gui/chrome.h"
#include "gui/input.h"
#include "gui/solitaire.h"

static app_t app;
static sol_t sol;
static uint32_t seed = 0x51ED5EEDu;

/* New Deal button, in the free felt between the waste and the foundations. */
#define SOL_NEW_X 120u
#define SOL_NEW_Y 3u
#define SOL_NEW_W 64u
#define SOL_NEW_H 20u

/* Letterbox offset: the layout is a fixed 400x300, so a resized (or
 * maximized) window centres the felt table on the surround. Zero whenever
 * the client is no larger than the natural one, so a shrink clips the
 * top-left exactly as it always did. Every fill goes through fill(), so
 * the offset lives in one place. */
static uint32_t sol_ox, sol_oy;

static void sol_recenter(void)
{
    sol_ox = app.cw > SOL_CLIENT_W ? (app.cw - SOL_CLIENT_W) / 2u : 0u;
    sol_oy = app.ch > SOL_CLIENT_H ? (app.ch - SOL_CLIENT_H) / 2u : 0u;
}

static void fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    app_fill(&app, x + sol_ox, y + sol_oy, w, h, rgb);
}

/* A 1 px outline: four fills, which is the cheapest frame the ABI offers. */
static void frame(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    if (w == 0u || h == 0u)
        return;
    fill(x, y, w, 1u, rgb);
    if (h > 1u)
        fill(x, y + h - 1u, w, 1u, rgb);
    if (h > 2u)
    {
        fill(x, y + 1u, 1u, h - 2u, rgb);
        if (w > 1u)
            fill(x + w - 1u, y + 1u, 1u, h - 2u, rgb);
    }
}

/* The 7x8 suit mark, one row at a time: only runs of ink become calls, so
 * the mark costs a handful of rectangles instead of 56 pixels. */
static void suit_glyph(uint32_t x, uint32_t y, uint8_t suit)
{
    const uint8_t *b = sol_suit_bitmap[suit & 3u];
    uint32_t col = sol_suit_color(suit);
    uint32_t r, c;
    for (r = 0; r < 8u; r++) /* bound: 8 */
    {
        c = 0u;
        while (c < 7u) /* bound: 7 */
        {
            if (b[r] & (uint8_t)(0x40u >> c))
            {
                uint32_t start = c;
                while (c < 7u && (b[r] & (uint8_t)(0x40u >> c)) != 0u) /* bound: 7 */
                    c++;
                fill(x + start, y + r, c - start, 1u, col);
            }
            else
                c++;
        }
    }
}

/* An empty pile slot: a sunken green outline, the 98 placeholder. */
static void slot(uint32_t x, uint32_t y)
{
    frame(x, y, SOL_CARD_W, SOL_CARD_H, SOL_SLOT_EDGE);
    frame(x + 1u, y + 1u, SOL_CARD_W - 2u, SOL_CARD_H - 2u, SOL_SLOT_EDGE);
}

/* One card. `sel` draws the navy pick-up frame instead of the grey edge. */
static void card_paint(uint32_t x, uint32_t y, const sol_card_t *c, int up, int sel)
{
    if (!up)
    {
        fill(x, y, SOL_CARD_W, SOL_CARD_H, SOL_CARD_BACK);
        frame(x, y, SOL_CARD_W, SOL_CARD_H, WIN98_HI);
        frame(x + 3u, y + 3u, SOL_CARD_W - 6u, SOL_CARD_H - 6u, WIN98_HI);
        return;
    }
    fill(x, y, SOL_CARD_W, SOL_CARD_H, SOL_CARD_FACE);
    frame(x, y, SOL_CARD_W, SOL_CARD_H, sel ? WIN98_TITLE : SOL_CARD_EDGE);
    if (sel)
        frame(x + 1u, y + 1u, SOL_CARD_W - 2u, SOL_CARD_H - 2u, WIN98_TITLE);
    app_text(&app, x + 2u + sol_ox, y + 3u + sol_oy, sol_rank_label(c->rank), SOL_CARD_W - 2u, sol_suit_color(c->suit));
    suit_glyph(x + 2u, y + 19u, c->suit);
}

/* "0 moves", "1 move", "2 moves": the counter sits on the felt, so the
 * singular reads as English instead of as a debug string. */
static void paint_moves(void)
{
    char buf[16];
    uint32_t n = ui_num_str(sol.moved, buf);
    const char *noun = (sol.moved == 1u) ? " move" : " moves";
    uint32_t i = 0;
    while (noun[i] != '\0' && n + 1u < (uint32_t)sizeof(buf)) /* bound: 6 */
        buf[n++] = noun[i++];
    buf[n] = '\0';
    app_text(&app, SOL_NEW_X + SOL_NEW_W + 8u + sol_ox, SOL_NEW_Y + 2u + sol_oy, buf, 64u, WIN98_CLIENT_BG);
}

static void paint_board(void)
{
    int i, j;
    app_fill(&app, 0, 0, app.cw, app.ch, SOL_FELT);

    if (sol.stock.n > 0u)
        card_paint(SOL_STOCK_X, SOL_TOP_Y, &sol.stock.c[sol.stock.n - 1u], 0, 0);
    else
        slot(SOL_STOCK_X, SOL_TOP_Y);

    if (sol.waste.n > 0u)
        card_paint(SOL_WASTE_X, SOL_TOP_Y, &sol.waste.c[sol.waste.n - 1u], 1, sol.sel_pile == SOL_SEL_WASTE);
    else
        slot(SOL_WASTE_X, SOL_TOP_Y);

    for (i = 0; i < (int)SOL_FOUND_N; i++) /* bound: SOL_FOUND_N */
    {
        uint32_t fx = sol_found_x(i);
        if (sol.found[i].n > 0u)
            card_paint(fx, SOL_FOUND_Y, &sol.found[i].c[sol.found[i].n - 1u], 1, 0);
        else
            slot(fx, SOL_FOUND_Y);
    }

    for (i = 0; i < (int)SOL_TAB_N; i++) /* bound: SOL_TAB_N */
    {
        const sol_pile_t *p = &sol.tab[i];
        uint32_t cx = sol_tab_x(i);
        if (p->n == 0u)
        {
            slot(cx, SOL_TAB_Y);
            continue;
        }
        for (j = 0; j < (int)p->n; j++) /* bound: SOL_MAX */
        {
            uint32_t cy = sol_tab_y(i, j, p->n);
            int sel = sol.sel_pile == i && sol.sel_idx == j;
            /* Every card but the last is painted only down to the next
             * card's top edge, so a long column never draws a full card
             * over the one below it. */
            if (j + 1 < (int)p->n)
            {
                uint32_t next = sol_tab_y(i, j + 1, p->n);
                uint32_t strip = next > cy ? next - cy : 1u;
                if (strip > SOL_CARD_H)
                    strip = SOL_CARD_H;
                if (!p->up[j])
                {
                    fill(cx, cy, SOL_CARD_W, strip, SOL_CARD_BACK);
                    fill(cx, cy, 1u, strip, WIN98_HI);
                    fill(cx + SOL_CARD_W - 1u, cy, 1u, strip, WIN98_HI);
                }
                else
                {
                    card_paint(cx, cy, &p->c[j], 1, sel);
                    fill(cx + 1u, cy + strip, SOL_CARD_W - 2u, SOL_CARD_H - strip, SOL_FELT);
                }
            }
            else
                card_paint(cx, cy, &p->c[j], p->up[j], sel);
        }
    }

    app_button(&app, SOL_NEW_X + sol_ox, SOL_NEW_Y + sol_oy, SOL_NEW_W, SOL_NEW_H, "New Deal", 1);
    paint_moves();

    /* The 98 win: every foundation complete. */
    if (sol.won)
    {
        uint32_t bx = app.cw >= 120u ? app.cw / 2u - 60u : 0u;
        uint32_t by = app.ch >= 28u ? app.ch / 2u - 14u : 0u;
        fill(bx, by, 120u, 28u, WIN98_FACE);
        app_bevel(&app, bx, by, 120u, 28u, 1);
        app_text(&app, bx + (120u - app_text_w("YOU WIN!")) / 2u, by + 6u, "YOU WIN!", 120u, WIN98_TEXT);
    }
    app_sync(&app);
}

static void new_deal(void)
{
    seed += 0x9E3779B9u;
    sol_deal(&sol, seed | 1u);
    paint_board();
}

static void board_click(uint32_t x, uint32_t y)
{
    if (x < sol_ox || y < sol_oy)
        return;
    x -= sol_ox;
    y -= sol_oy;
    if (x >= SOL_NEW_X && x < SOL_NEW_X + SOL_NEW_W && y >= SOL_NEW_Y && y < SOL_NEW_Y + SOL_NEW_H)
    {
        new_deal();
        return;
    }
    if (sol_click(&sol, x, y))
    {
        sol.won = (uint8_t)sol_win(&sol);
        paint_board();
    }
}

int app_main(void)
{
    app_event_t ev;

    sol_deal(&sol, seed);
    if (app_open(&app, SOL_CLIENT_W, SOL_CLIENT_H, "Solitaire") != 0)
        return 1;
    paint_board();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_SIZE:
            /* New client: recentre the fixed table on the felt surround
             * and repaint the board whole. */
            sol_recenter();
            paint_board();
            break;
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) == 1u)
                board_click(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_KEY:
            if (((uint32_t)ev.w[3] & 0xFFFFu) == 0u)
                break;
            if ((uint32_t)ev.w[2] == KEY_N)
                new_deal();
            else if ((uint32_t)ev.w[2] == KEY_SPACE)
            {
                if (sol_auto(&sol))
                {
                    sol.won = (uint8_t)sol_win(&sol);
                    paint_board();
                }
            }
            break;
        default:
            break;
        }
    }
    return 0;
}
