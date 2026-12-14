/* tests/test_apps.c - KATs for the Windows 98 app models in the desktop:
 * calc.h (Calculator, window id 0) and mines.h (Minesweeper, window id 4).
 *
 * Both headers are pure: no host calls, no allocation, no float. That is what
 * lets the arithmetic, the digit formatting and the click geometry be pinned
 * here instead of by looking at QEMU screenshots. */
#include <stdio.h>
#include <string.h>

#include "../userspace/gui/calc.h"
#include "../userspace/gui/mines.h"
#include "../userspace/gui/paint.h"
#include "../userspace/gui/solitaire.h"
#include "../userspace/gui/charmap.h"

#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while (0)

/* Type a string of keys at the calculator. 'r' = sqrt, 'n' = +/-, 'i' = 1/x,
 * '\b' = backspace, 27 = C, 127 = CE. */
static void keys(calc_t *c, const char *s)
{
    while (*s)
    {
        int k = calc_key_from_char(*s);
        if (k != CALC_K_NONE)
            calc_key(c, k);
        s++;
    }
}

static const char *shown(const calc_t *c)
{
    static char buf[32];
    calc_display(c, buf, (uint32_t)sizeof buf);
    return buf;
}

static int test_calc_arithmetic(void)
{
    calc_t c;

    calc_init(&c);
    CHECK(strcmp(shown(&c), "0") == 0);

    /* digits, then a bare '=' is a no-op */
    keys(&c, "123");
    CHECK(strcmp(shown(&c), "123") == 0);
    keys(&c, "=");
    CHECK(strcmp(shown(&c), "123") == 0);

    /* the four operations */
    calc_init(&c);
    keys(&c, "2+3=");
    CHECK(strcmp(shown(&c), "5") == 0);
    calc_init(&c);
    keys(&c, "7-9=");
    CHECK(strcmp(shown(&c), "-2") == 0);
    calc_init(&c);
    keys(&c, "6*7=");
    CHECK(strcmp(shown(&c), "42") == 0);
    calc_init(&c);
    keys(&c, "84/4=");
    CHECK(strcmp(shown(&c), "21") == 0);

    /* decimals: 1.5 + 2.25 = 3.75 */
    calc_init(&c);
    keys(&c, "1.5+2.25=");
    CHECK(strcmp(shown(&c), "3.75") == 0);

    /* a leading point reads as "0." and parses as 0 */
    calc_init(&c);
    keys(&c, ".5+1=");
    CHECK(strcmp(shown(&c), "1.5") == 0);

    /* chaining: 2+3+4= must be 9, not 5 */
    calc_init(&c);
    keys(&c, "2+3+4=");
    CHECK(strcmp(shown(&c), "9") == 0);

    /* an operator pressed twice replaces the pending one: 2+*3= is 6 */
    calc_init(&c);
    keys(&c, "2+*3=");
    CHECK(strcmp(shown(&c), "6") == 0);

    /* a digit after '=' starts a new entry, as 98 does */
    calc_init(&c);
    keys(&c, "2+3=");
    keys(&c, "7");
    CHECK(strcmp(shown(&c), "7") == 0);
    keys(&c, "=");
    CHECK(strcmp(shown(&c), "7") == 0);

    /* percent of the accumulator: 200 + 10 % = 220 (the press shows 20) */
    calc_init(&c);
    keys(&c, "200+10%");
    CHECK(strcmp(shown(&c), "20") == 0);
    keys(&c, "=");
    CHECK(strcmp(shown(&c), "220") == 0);

    /* sqrt and 1/x act on the display at once */
    calc_init(&c);
    keys(&c, "2r");
    CHECK(strcmp(shown(&c), "1.414213") == 0);
    calc_init(&c);
    keys(&c, "4r");
    CHECK(strcmp(shown(&c), "2") == 0);
    calc_init(&c);
    keys(&c, "4i");
    CHECK(strcmp(shown(&c), "0.25") == 0);

    /* +/- on a typed entry and on a result */
    calc_init(&c);
    keys(&c, "5n");
    CHECK(strcmp(shown(&c), "-5") == 0);
    /* -5 + 2 = -3 */
    keys(&c, "+2=");
    CHECK(strcmp(shown(&c), "-3") == 0);

    /* backspace shortens the entry; C clears everything */
    calc_init(&c);
    keys(&c, "123\b");
    CHECK(strcmp(shown(&c), "12") == 0);
    keys(&c, "\b\b");
    CHECK(strcmp(shown(&c), "0") == 0);
    keys(&c, "5+7");
    calc_key(&c, CALC_K_C);
    CHECK(strcmp(shown(&c), "0") == 0);

    /* CE clears the entry but keeps the pending operation: 5 + 7 CE 3 = 8 */
    calc_init(&c);
    keys(&c, "5+7");
    calc_key(&c, CALC_K_CE);
    CHECK(strcmp(shown(&c), "0") == 0);
    keys(&c, "3=");
    CHECK(strcmp(shown(&c), "8") == 0);

    return 0;
}

static int test_calc_errors(void)
{
    calc_t c;

    /* divide by zero is the 98 message, and only C clears it */
    calc_init(&c);
    keys(&c, "1/0=");
    CHECK(strcmp(shown(&c), "Cannot divide by zero.") == 0);
    keys(&c, "5");
    CHECK(strcmp(shown(&c), "5") == 0);
    CHECK(c.err == CALC_ERR_NONE); /* a digit starts over */

    calc_init(&c);
    keys(&c, "1/0=");
    calc_key(&c, CALC_K_C);
    CHECK(strcmp(shown(&c), "0") == 0);

    /* 1/0 through the unary key takes the same path */
    calc_init(&c);
    keys(&c, "0i");
    CHECK(strcmp(shown(&c), "Cannot divide by zero.") == 0);

    /* a product beyond 12 digits reports Overflow, never a wrapped value */
    calc_init(&c);
    keys(&c, "999999999999*999999999999=");
    CHECK(strcmp(shown(&c), "Overflow") == 0);

    return 0;
}

static int test_calc_geometry(void)
{
    uint32_t x, y, w, h;
    int k;

    /* layout fits a 400x300 surface */
    CHECK(CALC_CLIENT_W <= 400u && CALC_CLIENT_H <= 300u);

    /* every grid cell maps back to its own key */
    for (int row = 0; row < CALC_ROWS; row++)
    {
        for (int col = 0; col < CALC_COLS; col++)
        {
            int want = calc_cell_key(row, col);
            if (want == CALC_K_NONE)
                continue;
            calc_key_rect(row, col, &x, &y, &w, &h);
            k = calc_key_at(x + w / 2u, y + h / 2u);
            CHECK(k == want);
        }
    }

    /* the wide zero owns both of its columns */
    calc_key_rect(4, 0, &x, &y, &w, &h);
    CHECK(w == 2u * CALC_KEY_W + CALC_GAP);
    CHECK(calc_key_at(x + CALC_KEY_W, y + h / 2u) == CALC_K_D0);

    /* the tall equals owns its second row */
    calc_key_rect(3, 4, &x, &y, &w, &h);
    CHECK(h == 2u * CALC_KEY_H + CALC_GAP);
    CHECK(calc_key_at(x + w / 2u, y + CALC_KEY_H + 2u) == CALC_K_EQ);

    /* the gap between buttons and the display area are dead space */
    CHECK(calc_key_at(CALC_PAD + CALC_KEY_W + 1u, calc_key_y(1) + 2u) == CALC_K_NONE);
    CHECK(calc_key_at(CALC_PAD + 2u, CALC_PAD + 2u) == CALC_K_NONE);
    /* outside the client entirely */
    CHECK(calc_key_at(CALC_CLIENT_W + 10u, CALC_CLIENT_H + 10u) == CALC_K_NONE);

    return 0;
}

/* ---- Minesweeper ------------------------------------------------------- */

static int mine_count(const ms_t *m)
{
    int x, y, n = 0;
    for (y = 0; y < MS_H; y++)
        for (x = 0; x < MS_W; x++)
            n += m->mine[y][x] != 0;
    return n;
}

static int test_mines(void)
{
    ms_t m;

    /* layout fits the small (240x200) surface and the arena cap */
    CHECK(MS_CLIENT_W <= 240u && MS_CLIENT_H <= 200u);

    /* a fresh board: nothing placed, nothing revealed, ten mines left */
    ms_init(&m, 12345u);
    CHECK(!m.started && !m.over && m.face == MS_FACE_SMILE);
    CHECK(ms_mines_left(&m) == MS_MINES);
    CHECK(mine_count(&m) == 0);

    /* the first click is never a mine, and its neighbours are clear too */
    ms_open(&m, 4, 4);
    CHECK(m.started);
    CHECK(!m.over);
    CHECK(mine_count(&m) == MS_MINES);
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            CHECK(!m.mine[4 + dy][4 + dx]);
    CHECK(m.open[4][4]);
    CHECK(m.opened > 1); /* an empty first click floods */

    /* counts agree with the board */
    for (int y = 0; y < MS_H; y++)
        for (int x = 0; x < MS_W; x++)
            CHECK(m.num[y][x] == ms_count_around(&m, x, y));

    /* flags: planted, unplanted, and refused on a revealed cell */
    {
        int fx = 0, fy = 0, found = 0;
        for (int y = 0; y < MS_H && !found; y++)
            for (int x = 0; x < MS_W && !found; x++)
                if (!m.open[y][x])
                {
                    fx = x;
                    fy = y;
                    found = 1;
                }
        CHECK(found);
        ms_flag(&m, fx, fy);
        CHECK(m.flag[fy][fx] && ms_mines_left(&m) == MS_MINES - 1);
        ms_flag(&m, fx, fy);
        CHECK(!m.flag[fy][fx] && ms_mines_left(&m) == MS_MINES);
        ms_flag(&m, 4, 4); /* already revealed: no flag */
        CHECK(!m.flag[4][4]);
    }

    /* clicking a mine loses, and the face changes */
    ms_init(&m, 99u);
    ms_open(&m, 0, 0);
    {
        int mx = -1, my = -1;
        for (int y = 0; y < MS_H && mx < 0; y++)
            for (int x = 0; x < MS_W && mx < 0; x++)
                if (m.mine[y][x])
                {
                    mx = x;
                    my = y;
                }
        CHECK(mx >= 0);
        ms_open(&m, mx, my);
        CHECK(m.over && !m.won && m.face == MS_FACE_LOSE);
        /* a game that is over ignores both buttons */
        ms_flag(&m, 8, 8);
        CHECK(!m.flag[8][8]);
    }

    /* a full sweep wins: reveal every non-mine cell */
    ms_init(&m, 7u);
    ms_open(&m, 0, 0);
    for (int y = 0; y < MS_H; y++)
        for (int x = 0; x < MS_W; x++)
            if (!m.mine[y][x])
                ms_open(&m, x, y);
    CHECK(m.won && m.over && m.face == MS_FACE_WIN);
    CHECK(m.flags == MS_MINES); /* the win flags the rest */

    /* the smiley starts over */
    ms_reset(&m);
    CHECK(!m.started && !m.over && !m.won && m.opened == 0 && m.flags == 0);
    CHECK(m.face == MS_FACE_SMILE);

    /* geometry: every cell maps back to itself, gaps are dead space, the
     * smiley owns only its own button */
    for (int y = 0; y < MS_H; y++)
        for (int x = 0; x < MS_W; x++)
            CHECK(ms_cell_at(ms_cell_x(x) + MS_CELL / 2u, ms_cell_y(y) + MS_CELL / 2u) == y * MS_W + x);
    CHECK(ms_cell_at(0, 0) == -1);
    CHECK(ms_cell_at(MS_BOARD_X, MS_BOARD_Y - 1u) == -1);
    CHECK(ms_cell_at(MS_BOARD_X + MS_BOARD_W, MS_BOARD_Y) == -1);
    CHECK(ms_face_hit(MS_FACE_X + 1u, MS_FACE_Y + 1u));
    CHECK(!ms_face_hit(MS_FACE_X + MS_FACE_W, MS_FACE_Y));

    return 0;
}

/* ---- Paint ------------------------------------------------------------- */

static int test_paint(void)
{
    pa_t p;

    /* the client fits a full 400x300 surface and every control is inside it */
    CHECK(PA_CLIENT_W == 400u && PA_CLIENT_H == 300u);
    CHECK(PA_CANVAS_X + PA_CANVAS_W == PA_CLIENT_W);
    CHECK(PA_CANVAS_H + PA_PAL_H == PA_CLIENT_H);
    CHECK(PA_FG_Y + PA_FG_H < PA_CANVAS_H);
    CHECK(PA_SW_X0 + (PA_SW_N - 1) * PA_SW_DX + PA_SW_W <= PA_CLIENT_W);
    CHECK(PA_SW_Y + PA_SW_H <= PA_CLIENT_H);

    pa_init(&p);
    CHECK(p.tool == PA_TOOL_PENCIL && p.fg == 0 && !p.drawing);

    /* tool column: each button maps back to its own id, gaps are dead */
    for (int i = 0; i < PA_TOOL_N; i++)
    {
        uint32_t x, y, w, h;
        pa_tool_rect(i, &x, &y, &w, &h);
        CHECK(pa_tool_at(x + w / 2u, y + h / 2u, PA_CLIENT_H) == i);
        CHECK(pa_tool_at(x + w + 1u, y, PA_CLIENT_H) == -1);
        CHECK(y + h <= PA_CANVAS_H);
    }
    /* palette: each swatch maps back to its index, the band edges do not */
    for (int i = 0; i < PA_SW_N; i++)
    {
        uint32_t x, y, w, h;
        pa_swatch_rect(i, PA_CLIENT_H, &x, &y, &w, &h);
        CHECK(pa_swatch_at(x + 1u, y + 1u, PA_CLIENT_W, PA_CLIENT_H) == i);
    }
    CHECK(pa_swatch_at(PA_SW_X0 + 1u + PA_SW_DX, PA_SW_Y, PA_CLIENT_W, PA_CLIENT_H) == 1);
    CHECK(pa_swatch_at(0, 0, PA_CLIENT_W, PA_CLIENT_H) == -1);
    CHECK(pa_clear_at(PA_CLEAR_X + 1u, PA_CLEAR_Y + 1u, PA_CLIENT_H));
    CHECK(!pa_clear_at(PA_CLEAR_X + PA_CLEAR_W, PA_CLEAR_Y, PA_CLIENT_H));

    /* a press resolves to the control it landed on */
    CHECK(pa_press(&p, PA_CLEAR_X + 2u, PA_CLEAR_Y + 2u, PA_CLIENT_W, PA_CLIENT_H) == PA_ACT_CLEAR);
    CHECK(pa_press(&p, PA_TOOL_X + 2u, PA_TOOL_Y(PA_TOOL_RECT) + 2u, PA_CLIENT_W, PA_CLIENT_H) == PA_ACT_TOOL);
    CHECK(p.tool == PA_TOOL_RECT && !p.drawing);
    {
        uint32_t x, y, w, h;
        pa_swatch_rect(9, PA_CLIENT_H, &x, &y, &w, &h);
        CHECK(pa_press(&p, x + 1u, y + 1u, PA_CLIENT_W, PA_CLIENT_H) == PA_ACT_COLOR);
        CHECK(p.fg == 9 && pa_pen_rgb(&p) == pa_color(9));
    }
    /* canvas: a press anchors, a move advances only for freehand tools */
    CHECK(pa_press(&p, PA_CANVAS_X + 10u, 20u, PA_CLIENT_W, PA_CLIENT_H) == PA_ACT_DOWN);
    CHECK(p.drawing && p.ax == (int16_t)(PA_CANVAS_X + 10u) && p.ay == 20);
    CHECK(pa_move(&p, PA_CANVAS_X + 20u, 30u, PA_CLIENT_W, PA_CLIENT_H) == 0); /* rectangle: no preview */
    CHECK(pa_release(&p, PA_CANVAS_X + 40u, 50u, PA_CLIENT_W, PA_CLIENT_H) == 1); /* commits a shape */
    CHECK(!p.drawing);
    /* a freehand tool strokes as it moves and commits nothing on release */
    p.tool = PA_TOOL_PENCIL;
    CHECK(pa_press(&p, PA_CANVAS_X + 5u, 5u, PA_CLIENT_W, PA_CLIENT_H) == PA_ACT_DOWN);
    CHECK(pa_move(&p, PA_CANVAS_X + 6u, 6u, PA_CLIENT_W, PA_CLIENT_H) == 1);
    CHECK(p.lx == (int16_t)(PA_CANVAS_X + 6u) && p.ly == 6);
    CHECK(pa_move(&p, PA_CANVAS_X + 6u, 6u, PA_CLIENT_W, PA_CLIENT_H) == 0); /* same point: no segment */
    CHECK(pa_release(&p, PA_CANVAS_X + 6u, 6u, PA_CLIENT_W, PA_CLIENT_H) == 0);
    /* a release without a press is a no-op */
    CHECK(pa_release(&p, PA_CANVAS_X + 1u, 1u, PA_CLIENT_W, PA_CLIENT_H) == 0);
    /* presses outside every control do nothing */
    CHECK(pa_press(&p, 0, PA_CANVAS_H, PA_CLIENT_W, PA_CLIENT_H) == PA_ACT_NONE);
    CHECK(pa_press(&p, PA_CLIENT_W - 1u, PA_CANVAS_H, PA_CLIENT_W, PA_CLIENT_H) == PA_ACT_NONE);

    /* dynamic geometry: a taller/wider client moves the palette band and
     * grows the canvas; a shorter one clips the column and swatches */
    CHECK(pa_pal_y(PA_CLIENT_H) == PA_PAL_Y && pa_canvas_h(PA_CLIENT_H) == PA_CANVAS_H);
    CHECK(pa_pal_y(400u) == 400u - PA_PAL_H && pa_canvas_h(400u) == 400u - PA_PAL_H);
    CHECK(pa_canvas_w(500u) == 500u - PA_CANVAS_X);
    CHECK(pa_canvas_w(PA_CANVAS_X) == 0u && pa_pal_y(PA_PAL_H) == 0u);
    CHECK(pa_canvas_ok(PA_CLIENT_W - 1u, pa_canvas_h(400u) - 1u, PA_CLIENT_W, 400u));
    CHECK(!pa_canvas_ok(PA_CANVAS_X - 1u, 0u, PA_CLIENT_W, 400u));
    CHECK(pa_tool_at(6u, 3u, 400u) == 0);
    CHECK(pa_tool_at(6u, pa_pal_y(400u), 400u) == -1); /* on the band: not a tool */
    {
        uint32_t x, y, w, h;
        pa_swatch_rect(0, 400u, &x, &y, &w, &h);
        CHECK(y == 400u - PA_PAL_H + 3u);
        CHECK(pa_press(&p, x + 1u, y + 1u, PA_CLIENT_W, 400u) == PA_ACT_COLOR);
        CHECK(pa_swatch_at(PA_CLIENT_W - 1u, y + 1u, 100u, 400u) == -1); /* clipped */
    }
    /* radii: pencil 1, brush 2, eraser 5, shapes thin */
    CHECK(pa_radius(PA_TOOL_PENCIL) == 1 && pa_radius(PA_TOOL_BRUSH) == 2);
    CHECK(pa_radius(PA_TOOL_ERASER) == 5 && pa_radius(PA_TOOL_LINE) == 1);
    CHECK(!pa_is_shape(PA_TOOL_PENCIL) && pa_is_shape(PA_TOOL_LINE) &&
          pa_is_shape(PA_TOOL_RECT) && pa_is_shape(PA_TOOL_ELLIPSE));

    return 0;
}

/* ---- Solitaire --------------------------------------------------------- */

static int sol_count(const sol_t *g)
{
    int n = g->stock.n + g->waste.n, i;
    for (i = 0; i < (int)SOL_TAB_N; i++)
        n += g->tab[i].n;
    for (i = 0; i < (int)SOL_FOUND_N; i++)
        n += g->found[i].n;
    return n;
}

static int sol_card_seen(const sol_t *g, uint8_t rank, uint8_t suit, int *count)
{
    int i, j, seen = 0;
    for (i = 0; i < (int)SOL_MAX; i++) /* bound: SOL_MAX */
    {
        if (i < (int)g->stock.n && g->stock.c[i].rank == rank && g->stock.c[i].suit == suit)
            seen++;
        if (i < (int)g->waste.n && g->waste.c[i].rank == rank && g->waste.c[i].suit == suit)
            seen++;
        for (j = 0; j < (int)SOL_TAB_N; j++)
            if (i < (int)g->tab[j].n && g->tab[j].c[i].rank == rank && g->tab[j].c[i].suit == suit)
                seen++;
        for (j = 0; j < (int)SOL_FOUND_N; j++)
            if (i < (int)g->found[j].n && g->found[j].c[i].rank == rank && g->found[j].c[i].suit == suit)
                seen++;
    }
    *count = seen;
    return seen == 1;
}

/* Build a scripted board: every pile empty, then the caller fills it. */
static void sol_clear(sol_t *g)
{
    int i;
    for (i = 0; i < (int)SOL_MAX; i++) /* bound: SOL_MAX */
    {
        g->stock.n = 0;
        g->waste.n = 0;
    }
    for (i = 0; i < (int)SOL_TAB_N; i++)
    {
        g->tab[i].n = 0;
    }
    for (i = 0; i < (int)SOL_FOUND_N; i++)
        g->found[i].n = 0;
    g->sel_pile = SOL_SEL_NONE;
    g->sel_idx = 0;
    g->moved = 0;
    g->won = 0;
}

static void sol_push(sol_pile_t *p, uint8_t rank, uint8_t suit, int up)
{
    p->c[p->n].rank = rank;
    p->c[p->n].suit = suit;
    p->up[p->n] = (uint8_t)up;
    p->n++;
}

static int test_solitaire(void)
{
    sol_t g, h;
    int i;

    /* the client fits a full surface and the board is inside it */
    CHECK(SOL_CLIENT_W == 400u && SOL_CLIENT_H == 300u);
    CHECK(SOL_TAB_X0 + (SOL_TAB_N - 1) * SOL_DX + SOL_CARD_W < SOL_FOUND_X0);
    CHECK(SOL_FOUND_X0 + (SOL_FOUND_N - 1) * SOL_DX + SOL_CARD_W <= SOL_CLIENT_W);
    CHECK(SOL_TAB_Y + SOL_CARD_H <= SOL_CLIENT_H);
    /* a 13-card column still ends inside the client */
    CHECK(SOL_TAB_Y + 12u * sol_step(13u) + SOL_CARD_H <= SOL_CLIENT_H);
    CHECK(sol_step(1) == SOL_TAB_STEP);

    /* deal: 28 tableau cards, 24 in the stock, one card each, top face up */
    sol_deal(&g, 0x51ED5EEDu);
    CHECK(sol_count(&g) == SOL_MAX);
    CHECK(g.stock.n == 24);
    CHECK(g.waste.n == 0 && g.sel_pile == SOL_SEL_NONE && !g.won);
    for (i = 0; i < (int)SOL_TAB_N; i++)
    {
        CHECK(g.tab[i].n == (uint8_t)(i + 1));
        for (int j = 0; j < (int)g.tab[i].n; j++)
            CHECK(g.tab[i].up[j] == (uint8_t)(j == (int)g.tab[i].n - 1));
    }
    /* every card of the deck appears exactly once, and the same seed deals
     * the same game */
    for (i = 0; i < 52; i++)
    {
        int n = 0;
        CHECK(sol_card_seen(&g, (uint8_t)(i % 13 + 1), (uint8_t)(i / 13), &n));
    }
    h = g;
    sol_deal(&h, 0x51ED5EEDu);
    for (i = 0; i < (int)SOL_TAB_N; i++)
        CHECK(h.tab[i].c[0].rank == g.tab[i].c[0].rank &&
              h.tab[i].c[0].suit == g.tab[i].c[0].suit);

    /* stock -> waste, and the waste recycled back into the stock */
    sol_clear(&g);
    sol_push(&g.stock, 5, SOL_HEARTS, 0);
    sol_push(&g.stock, 9, SOL_SPADES, 0);
    CHECK(sol_draw(&g) && g.waste.n == 1 && g.stock.n == 1);
    CHECK(g.waste.c[0].rank == 9); /* the stock top is dealt first */
    CHECK(sol_draw(&g) && g.waste.n == 2 && g.stock.n == 0);
    CHECK(sol_draw(&g) && g.stock.n == 2 && g.waste.n == 0); /* recycle */
    /* the recycled stock keeps the deal order: its top is the 9 again, so
     * the next draw repeats the same card (98's unlimited redeal) */
    CHECK(g.stock.c[0].rank == 5 && g.stock.c[1].rank == 9);
    CHECK(sol_draw(&g) && g.waste.n == 1 && g.waste.c[0].rank == 9);

    /* tableau stacking: alternate colour only, and a King is the only card
     * that may start an empty column */
    sol_clear(&g);
    sol_push(&g.tab[0], 8, SOL_SPADES, 0); /* face down */
    sol_push(&g.tab[0], 7, SOL_HEARTS, 1);
    sol_push(&g.tab[1], 8, SOL_CLUBS, 1);
    CHECK(sol_move_tab(&g, 0, 1, 1)); /* 7H onto 8C (one rank higher) */
    CHECK(g.tab[0].n == 1 && g.tab[1].n == 2);
    CHECK(g.tab[0].up[0] == 1); /* the exposed card flipped */
    CHECK(g.moved == 1);
    /* a King onto an empty column, then a non-King refused */
    sol_clear(&g);
    sol_push(&g.tab[0], 13, SOL_HEARTS, 1);
    sol_push(&g.tab[1], 2, SOL_CLUBS, 1);
    CHECK(sol_move_tab(&g, 0, 0, 2));
    CHECK(g.tab[2].n == 1 && g.tab[0].n == 0);
    CHECK(!sol_move_tab(&g, 1, 0, 3)); /* the 2 is not a King */
    /* same colour refuses, wrong order refuses, face-down run refuses */
    sol_clear(&g);
    sol_push(&g.tab[0], 4, SOL_HEARTS, 1);
    sol_push(&g.tab[1], 5, SOL_DIAMONDS, 1);
    CHECK(!sol_move_tab(&g, 0, 0, 1)); /* both red */
    sol_clear(&g);
    sol_push(&g.tab[0], 3, SOL_HEARTS, 1);
    sol_push(&g.tab[1], 5, SOL_CLUBS, 1);
    CHECK(!sol_move_tab(&g, 0, 0, 1)); /* two ranks apart */
    sol_clear(&g);
    sol_push(&g.tab[0], 9, SOL_HEARTS, 0); /* face down */
    CHECK(!sol_run_ok(&g.tab[0], 0));
    CHECK(!sol_move_tab(&g, 0, 0, 1));
    /* a whole run moves together */
    sol_clear(&g);
    sol_push(&g.tab[0], 9, SOL_SPADES, 1);
    sol_push(&g.tab[0], 8, SOL_HEARTS, 1);
    sol_push(&g.tab[0], 7, SOL_CLUBS, 1);
    sol_push(&g.tab[1], 10, SOL_DIAMONDS, 1);
    CHECK(sol_move_tab(&g, 0, 0, 1));
    CHECK(g.tab[1].n == 4 && g.tab[0].n == 0);
    CHECK(g.tab[1].c[3].rank == 7);

    /* foundations: Ace first, same suit ascending, one card at a time */
    sol_clear(&g);
    sol_push(&g.tab[0], 2, SOL_HEARTS, 1);
    CHECK(!sol_move_found(&g, 0, 0, 0));
    sol_push(&g.tab[1], 1, SOL_CLUBS, 1);
    CHECK(sol_move_found(&g, 1, 0, 2));
    CHECK(g.found[2].n == 1 && g.found[2].c[0].rank == 1);
    CHECK(!sol_move_found(&g, 0, 0, 2)); /* 2H onto the club Ace */
    sol_clear(&g);
    sol_push(&g.tab[0], 1, SOL_SPADES, 1);
    CHECK(sol_move_found(&g, 0, 0, 0));
    CHECK(g.found[0].n == 1 && g.tab[0].n == 0);
    sol_push(&g.tab[0], 2, SOL_SPADES, 1);
    CHECK(sol_move_found(&g, 0, 0, 0)); /* 2S on the spade Ace */
    CHECK(g.found[0].n == 2 && g.tab[0].n == 0);
    /* a buried card cannot jump to the foundation */
    sol_push(&g.tab[0], 3, SOL_SPADES, 1);
    sol_push(&g.tab[0], 4, SOL_SPADES, 1);
    CHECK(!sol_move_found(&g, 0, 0, 0));

    /* waste moves */
    sol_clear(&g);
    sol_push(&g.waste, 6, SOL_DIAMONDS, 1);
    sol_push(&g.tab[0], 7, SOL_SPADES, 1);
    CHECK(sol_waste_tab(&g, 0));
    CHECK(g.tab[0].n == 2 && g.waste.n == 0);
    sol_clear(&g);
    sol_push(&g.waste, 1, SOL_DIAMONDS, 1);
    CHECK(sol_waste_found(&g, 1));
    CHECK(g.found[1].n == 1 && g.waste.n == 0);

    /* clicks: stock draws, a card selects, a destination moves, and a press
     * on the same card clears the selection */
    sol_deal(&g, 0x51ED5EEDu);
    CHECK(sol_click(&g, SOL_STOCK_X + 1u, SOL_TOP_Y + 1u) == 1);
    CHECK(g.waste.n == 1 && g.stock.n == 23);
    CHECK(sol_click(&g, SOL_WASTE_X + 1u, SOL_TOP_Y + 1u) == 1);
    CHECK(g.sel_pile == SOL_SEL_WASTE);
    CHECK(sol_click(&g, SOL_WASTE_X + 1u, SOL_TOP_Y + 1u) == 1);
    CHECK(g.sel_pile == SOL_SEL_NONE);
    /* the tab hit test maps a click to the card it lands on */
    {
        int idx = -1;
        uint32_t x = sol_tab_x(2) + 1u;
        uint32_t y = sol_tab_y(2, 2, g.tab[2].n) + 1u;
        CHECK(sol_tab_hit(&g, x, y, &idx) == 2 && idx == 2);
        CHECK(sol_tab_hit(&g, sol_tab_x(0) + 1u, 2u, &idx) == -1); /* above the tableau */
    }
    /* selecting a face-up card and dropping it on a legal column moves it */
    sol_clear(&g);
    sol_push(&g.tab[0], 5, SOL_SPADES, 1);
    sol_push(&g.tab[1], 6, SOL_HEARTS, 1);
    CHECK(sol_click(&g, sol_tab_x(0) + 1u, sol_tab_y(0, 0, 1) + 1u) == 1);
    CHECK(g.sel_pile == 0 && g.sel_idx == 0);
    CHECK(sol_click(&g, sol_tab_x(1) + 1u, sol_tab_y(1, 0, 1) + 1u) == 1);
    CHECK(g.tab[1].n == 2 && g.tab[0].n == 0 && g.sel_pile == SOL_SEL_NONE);
    /* an illegal drop leaves the board alone but re-picks nothing face-down */
    sol_clear(&g);
    sol_push(&g.tab[0], 5, SOL_SPADES, 0); /* face down */
    sol_push(&g.tab[1], 6, SOL_HEARTS, 1);
    CHECK(sol_click(&g, sol_tab_x(0) + 1u, sol_tab_y(0, 0, 1) + 1u) == 0);
    CHECK(g.sel_pile == SOL_SEL_NONE);

    /* auto (Space): sends the selected card to the first foundation */
    sol_clear(&g);
    sol_push(&g.tab[0], 1, SOL_HEARTS, 1);
    g.sel_pile = 0;
    g.sel_idx = 0;
    CHECK(sol_auto(&g) && g.found[0].n == 1 && g.tab[0].n == 0);

    /* a won board has 13 cards on every foundation */
    sol_clear(&g);
    for (i = 0; i < (int)SOL_FOUND_N; i++)
        for (int r = 1; r <= 13; r++)
            sol_push(&g.found[i], (uint8_t)r, (uint8_t)i, 1);
    CHECK(sol_win(&g));
    g.found[3].n = 12;
    CHECK(!sol_win(&g));

    return 0;
}

/* ---- Character Map ----------------------------------------------------- */

static int test_charmap(void)
{
    cm_t c;
    uint32_t i;

    /* the page fits the client and the grid holds the whole printable set */
    CHECK(CM_N == 96u && CM_COLS * CM_ROWS == (int)CM_N);
    CHECK(CM_GRID_X + CM_GRID_W <= CM_CLIENT_W);
    CHECK(CM_GRID_Y + CM_GRID_H <= CM_LABEL_Y);
    CHECK(CM_FIELD_X + CM_FIELD_W <= CM_CLIENT_W);
    CHECK(CM_BTN_COPY_X > CM_FIELD_X && CM_BTN_COPY_X + CM_BTN_W < CM_BTN_CLEAR_X);
    CHECK(CM_BTN_CLEAR_X + CM_BTN_W <= CM_CLIENT_W);
    CHECK(CM_BTN_Y + CM_BTN_H <= CM_CLIENT_H);
    CHECK(CM_FIELD_Y + CM_FIELD_H < CM_BTN_Y);
    /* the string bound is the console-typing path's bound */
    CHECK(CM_STR_MAX == 38);

    cm_init(&c);
    CHECK(c.sel == 0 && c.len == 0 && c.text[0] == '\0');
    CHECK(cm_char(0) == ' ' && cm_char(1) == '!' && cm_char(CM_N - 1u) == (char)127);

    /* every cell maps back to itself and the gaps between cells are dead */
    for (i = 0; i < CM_N; i++) /* bound: CM_N */
    {
        uint32_t x, y, w, h;
        cm_cell_rect(i, &x, &y, &w, &h);
        CHECK(cm_cell_at(x + 1u, y + 1u) == (int)i);
        CHECK(x + w <= CM_GRID_X + CM_GRID_W && y + h <= CM_GRID_Y + CM_GRID_H);
    }
    CHECK(cm_cell_at(0, 0) == -1);
    CHECK(cm_cell_at(CM_GRID_X - 1u, CM_GRID_Y) == -1);
    CHECK(cm_cell_at(CM_GRID_X + CM_GRID_W, CM_GRID_Y) == -1);
    CHECK(cm_cell_at(CM_GRID_X, CM_GRID_Y + CM_GRID_H) == -1);

    /* a cell press selects and appends; the field shows just those bytes */
    {
        uint32_t x, y, w, h;
        cm_cell_rect(CM_COLS + 5u, &x, &y, &w, &h); /* row 1, col 5: '6' */
        CHECK(cm_press(&c, x + 1u, y + 1u) == CM_ACT_SELECT);
        CHECK(c.sel == CM_COLS + 5u);
        CHECK(c.len == 1 && c.text[0] == cm_char(CM_COLS + 5u));
    }
    /* the buttons hit-test where they are painted, cells do not answer for
     * them */
    CHECK(cm_button_at(CM_BTN_COPY_X + 1u, CM_BTN_Y + 1u) == CM_BTN_COPY);
    CHECK(cm_button_at(CM_BTN_CLEAR_X + 1u, CM_BTN_Y + 1u) == CM_BTN_CLEAR);
    CHECK(cm_button_at(CM_BTN_COPY_X - 1u, CM_BTN_Y) == -1);
    CHECK(cm_button_at(10, 10) == -1);
    CHECK(cm_press(&c, CM_BTN_COPY_X + 2u, CM_BTN_Y + 2u) == CM_ACT_COPY);
    CHECK(cm_press(&c, CM_BTN_CLEAR_X + 2u, CM_BTN_Y + 2u) == CM_ACT_CLEAR);
    CHECK(c.len == 0 && c.text[0] == '\0');
    /* a press on nothing changes nothing */
    CHECK(cm_press(&c, 2, 2) == CM_ACT_NONE && c.len == 0);

    /* append/backspace, and the field bound is enforced, not overrun */
    for (i = 0; i < (uint32_t)CM_STR_MAX + 5u; i++) /* bound: CM_STR_MAX+5 */
        (void)cm_append(&c, 'A');
    CHECK(c.len == CM_STR_MAX);
    CHECK(c.text[CM_STR_MAX] == '\0');
    CHECK(cm_backspace(&c) && c.len == CM_STR_MAX - 1);
    while (cm_backspace(&c))
        ;
    CHECK(c.len == 0 && !cm_backspace(&c));

    /* arrows stay on the grid (no wrap) */
    cm_init(&c);
    cm_move(&c, -1, 0);
    CHECK(c.sel == 0);
    cm_move(&c, 0, -1);
    CHECK(c.sel == 0);
    cm_move(&c, 1, 0);
    CHECK(c.sel == 1);
    cm_move(&c, 0, 1);
    CHECK(c.sel == 1 + CM_COLS);
    for (i = 0; i < 20u; i++) /* bound: 20 */
        cm_move(&c, 1, 0);
    CHECK(c.sel % CM_COLS == CM_COLS - 1); /* stops at the row end */
    for (i = 0; i < 20u; i++) /* bound: 20 */
        cm_move(&c, 0, 1);
    CHECK(c.sel / CM_COLS == CM_ROWS - 1); /* stops at the last row */

    return 0;
}

int main(void)
{
    if (test_calc_arithmetic() || test_calc_errors() || test_calc_geometry())
        return 1;
    printf("calc: PASS\n");
    if (test_mines())
        return 1;
    printf("mines: PASS\n");
    if (test_paint())
        return 1;
    printf("paint: PASS\n");
    if (test_solitaire())
        return 1;
    printf("solitaire: PASS\n");
    if (test_charmap())
        return 1;
    printf("charmap: PASS\n");
    printf("test_apps: ALL PASS\n");
    return 0;
}
