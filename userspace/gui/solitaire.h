/* userspace/gui/solitaire.h - Klondike Solitaire, the 98 pack (window id 6).
 *
 * The 98 deal without the drag: one card at a time, click the source then
 * the destination, which is the whole interaction this desktop has (a press
 * either picks up a window or acts inside one; there is no free-floating
 * drag of a client-owned card). Everything else is the real game - a
 * seven-column tableau, four foundations, a stock that deals one card to
 * the waste and takes its whole waste back when it runs out, alternate
 * colour descending on the tableau, Ace-to-King by suit on the
 * foundations, and hidden cards that flip as soon as a move exposes them.
 *
 * HIDDEN INFORMATION. The stock is the only pile with face-down cards, and
 * its order is exactly the shuffled remainder of the deck, so the model
 * keeps the whole deck in plain arrays with an `up` flag per card: the
 * painter reads the flag, and there is no second representation that could
 * disagree with it.
 *
 * The pile arrays are fixed 52-entry arrays per pile. That is 52 * 5 bytes
 * over 13 piles, ~3.5 KB, which the gui image has; it also means no
 * allocation and no pointer graph, so tests can copy a game by value and
 * check each rule directly.
 *
 * Portable C99, stdint.h only. No allocation, no float, no host calls.
 */
#ifndef GUI_SOLITAIRE_H
#define GUI_SOLITAIRE_H

#include <stdint.h>

/* ---- geometry (client pixels, 400x300) --------------------------------- */
#define SOL_CLIENT_W 400u
#define SOL_CLIENT_H 300u

#define SOL_CARD_W 32u
#define SOL_CARD_H 44u
#define SOL_GAP 3u
#define SOL_DX (SOL_CARD_W + SOL_GAP) /* 35 */

#define SOL_TAB_N 7
#define SOL_FOUND_N 4

#define SOL_TOP_Y 3u
#define SOL_TAB_Y 52u
#define SOL_TAB_X0 4u
#define SOL_STOCK_X 4u
#define SOL_WASTE_X (SOL_STOCK_X + SOL_DX) /* 39 */
#define SOL_FOUND_X0 256u
#define SOL_FOUND_Y 3u

/* Cascade step for tableau cards. A long column compresses the step so the
 * last card still lands inside the client area: SOL_TAB_SPAN is the room
 * below the first card. */
#define SOL_TAB_STEP 14u
#define SOL_TAB_SPAN (SOL_CLIENT_H - SOL_TAB_Y - SOL_CARD_H) /* 204 */

/* ---- card face paint data --------------------------------------------- *
 * Shared by the Solitaire app and the server's fallback panel so a card
 * cannot look like one thing in each. The suit marks are 7x8 one-bit
 * bitmaps; the painter turns an ink bit into a pixel.
 */
#define SOL_FELT 0x008000u
#define SOL_CARD_FACE 0xFFFFFFu
#define SOL_CARD_EDGE 0x404040u
#define SOL_CARD_BACK 0x000080u
#define SOL_SLOT_EDGE 0x006000u

static const uint8_t sol_suit_bitmap[4][8] = {
    /* hearts */
    {0x22, 0x77, 0x7F, 0x7F, 0x3E, 0x1C, 0x08, 0x00},
    /* diamonds */
    {0x08, 0x1C, 0x3E, 0x7F, 0x3E, 0x1C, 0x08, 0x00},
    /* clubs */
    {0x08, 0x1C, 0x08, 0x36, 0x7F, 0x7F, 0x3E, 0x00},
    /* spades */
    {0x08, 0x1C, 0x3E, 0x7F, 0x7F, 0x08, 0x1C, 0x00},
};

static inline const char *sol_rank_label(uint8_t rank)
{
    static const char *const face[3] = {"J", "Q", "K"};
    static char digit[2];
    if (rank >= 11u)
        return rank >= 14u ? digit : face[rank - 11u];
    if (rank == 10u)
        return "10";
    digit[0] = (rank == 1u) ? 'A' : (char)('0' + (int)rank);
    digit[1] = '\0';
    return digit;
}

/* ---- cards ------------------------------------------------------------ */
#define SOL_HEARTS 0 /* red */
#define SOL_DIAMONDS 1 /* red */
#define SOL_CLUBS 2  /* black */
#define SOL_SPADES 3 /* black */

typedef struct
{
    uint8_t rank; /* 1 (Ace) .. 13 (King) */
    uint8_t suit; /* SOL_HEARTS..SOL_SPADES */
} sol_card_t;

#define SOL_MAX 52

typedef struct
{
    uint8_t n;
    sol_card_t c[SOL_MAX];
    uint8_t up[SOL_MAX]; /* 1 = face up */
} sol_pile_t;

/* Selection: none, the waste top, or a tableau column (sel_idx is the
 * first card of the run being moved). */
#define SOL_SEL_NONE (-1)
#define SOL_SEL_WASTE (-2)

typedef struct
{
    sol_pile_t tab[SOL_TAB_N];
    sol_pile_t stock; /* all face down; the top is c[n-1] */
    sol_pile_t waste; /* all face up; the top is c[n-1] */
    sol_pile_t found[SOL_FOUND_N];
    int sel_pile;  /* SOL_SEL_NONE, SOL_SEL_WASTE or a tableau column */
    int sel_idx;   /* index of the selected card inside that pile */
    uint32_t moved; /* successful moves, for the status line */
    uint8_t won;
} sol_t;

/* ---- rules (pure) ----------------------------------------------------- */

static inline int sol_suit_red(uint8_t suit)
{
    return suit == (uint8_t)SOL_HEARTS || suit == (uint8_t)SOL_DIAMONDS;
}

/* Red or black, for the rank label and the suit mark. */
static inline uint32_t sol_suit_color(uint8_t suit)
{
    return sol_suit_red(suit) ? 0xC00000u : 0x000000u;
}

/* Can `card` be stacked on `onto` in the tableau: one rank lower and the
 * other colour. */
static inline int sol_stack_ok(const sol_card_t *card, const sol_card_t *onto)
{
    return onto->rank == (uint8_t)(card->rank + 1u) &&
           sol_suit_red(card->suit) != sol_suit_red(onto->suit);
}

/* Can `card` go on foundation pile `dst`: an Ace starts it, then only the
 * same suit one rank higher. */
static inline int sol_found_ok(const sol_card_t *card, const sol_pile_t *dst)
{
    if (dst->n == 0u)
        return card->rank == 1u;
    return dst->c[dst->n - 1u].suit == card->suit &&
           dst->c[dst->n - 1u].rank + 1u == card->rank;
}

/* 1 when cards idx..n-1 of a pile are face up and form a descending
 * alternate-colour run - the only thing a tableau click may pick up. */
static inline int sol_run_ok(const sol_pile_t *p, int idx)
{
    int i;
    if (idx < 0 || idx >= (int)p->n)
        return 0;
    for (i = idx; i < (int)p->n; i++) /* bound: SOL_MAX */
    {
        if (!p->up[i])
            return 0;
        if (i > idx && !sol_stack_ok(&p->c[i], &p->c[i - 1]))
            return 0;
    }
    return 1;
}

/* ---- shuffle ---------------------------------------------------------- */

static inline uint32_t sol_rand(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *s = x;
    return x;
}

/* Fisher-Yates over a freshly built 52-card deck, then the deal: column i
 * gets i+1 cards with only the last one face up, and the 24 cards left go
 * to the stock. A fixed seed deals the same game, so a test can pin it. */
static inline void sol_deal(sol_t *g, uint32_t seed)
{
    sol_card_t deck[SOL_MAX];
    uint32_t s = seed ? seed : 0x9E3779B9u;
    int i, j, k = 0;

    for (i = 0; i < (int)SOL_MAX; i++) /* bound: SOL_MAX */
    {
        deck[i].suit = (uint8_t)(i / 13);
        deck[i].rank = (uint8_t)(i % 13 + 1);
    }
    for (i = (int)SOL_MAX - 1; i > 0; i--) /* bound: SOL_MAX */
    {
        uint32_t r = sol_rand(&s) % (uint32_t)(i + 1);
        sol_card_t t = deck[i];
        deck[i] = deck[(int)r];
        deck[(int)r] = t;
    }

    g->stock.n = 0;
    g->waste.n = 0;
    g->sel_pile = SOL_SEL_NONE;
    g->sel_idx = 0;
    g->moved = 0;
    g->won = 0;
    for (j = 0; j < (int)SOL_FOUND_N; j++) /* bound: SOL_FOUND_N */
        g->found[j].n = 0;
    for (j = 0; j < (int)SOL_TAB_N; j++) /* bound: SOL_TAB_N */
    {
        g->tab[j].n = 0;
        for (i = 0; i <= j; i++) /* bound: SOL_TAB_N */
        {
            g->tab[j].c[i] = deck[k++];
            g->tab[j].up[i] = (uint8_t)(i == j);
        }
        g->tab[j].n = (uint8_t)(j + 1);
    }
    for (i = k; i < (int)SOL_MAX; i++) /* bound: SOL_MAX */
    {
        g->stock.c[g->stock.n] = deck[i];
        g->stock.up[g->stock.n] = 0;
        g->stock.n++;
    }
}

/* ---- state helpers ---------------------------------------------------- */

static inline sol_card_t *sol_top(sol_pile_t *p)
{
    return p->n ? &p->c[p->n - 1u] : (sol_card_t *)0;
}

/* Flip the top tableau card of column j if the move exposed a face-down
 * one. Runs after every removal, which is the only way a card is exposed. */
static inline void sol_flip(sol_t *g, int j)
{
    sol_pile_t *p = &g->tab[j];
    if (p->n && !p->up[p->n - 1u])
        p->up[p->n - 1u] = 1u;
}

/* Move the run that starts at `idx` of tableau column `from` onto column
 * `to`. Rejects: an invalid run, a destination that will not take the first
 * card, the same column, or a non-King onto an empty column (Klondike's
 * rule). Returns 1 when the board changed. */
static inline int sol_move_tab(sol_t *g, int from, int idx, int to)
{
    sol_pile_t *src, *dst;
    int count, i;

    if (from < 0 || from >= (int)SOL_TAB_N || to < 0 || to >= (int)SOL_TAB_N)
        return 0;
    if (from == to)
        return 0;
    src = &g->tab[from];
    dst = &g->tab[to];
    if (!sol_run_ok(src, idx))
        return 0;
    if (dst->n == 0u)
    {
        if (src->c[idx].rank != 13u)
            return 0;
    }
    else if (!sol_stack_ok(&src->c[idx], &dst->c[dst->n - 1u]))
        return 0;
    count = (int)src->n - idx;
    if (dst->n + count > SOL_MAX)
        return 0;
    for (i = 0; i < count; i++) /* bound: SOL_MAX */
    {
        dst->c[dst->n] = src->c[idx + i];
        dst->up[dst->n] = src->up[idx + i];
        dst->n++;
    }
    src->n = (uint8_t)idx;
    sol_flip(g, from);
    g->moved++;
    return 1;
}

/* Move the run starting at `idx` of column `from` to foundation `f`. Only
 * a single card can go to a foundation, so a run longer than one is
 * rejected (the top card it would leave behind is a separate move). */
static inline int sol_move_found(sol_t *g, int from, int idx, int f)
{
    sol_pile_t *src, *dst;
    if (from < 0 || from >= (int)SOL_TAB_N || f < 0 || f >= (int)SOL_FOUND_N)
        return 0;
    src = &g->tab[from];
    dst = &g->found[f];
    if (idx < 0 || idx != (int)src->n - 1)
        return 0;
    if (!src->up[idx] || !sol_found_ok(&src->c[idx], dst))
        return 0;
    dst->c[dst->n] = src->c[idx];
    dst->up[dst->n] = 1u;
    dst->n++;
    src->n = (uint8_t)idx;
    sol_flip(g, from);
    g->moved++;
    return 1;
}

/* Waste top onto tableau column `to`. */
static inline int sol_waste_tab(sol_t *g, int to)
{
    sol_pile_t *dst;
    if (to < 0 || to >= (int)SOL_TAB_N || g->waste.n == 0u)
        return 0;
    dst = &g->tab[to];
    if (dst->n == 0u)
    {
        if (g->waste.c[g->waste.n - 1u].rank != 13u)
            return 0;
    }
    else if (!sol_stack_ok(&g->waste.c[g->waste.n - 1u], &dst->c[dst->n - 1u]))
        return 0;
    dst->c[dst->n] = g->waste.c[g->waste.n - 1u];
    dst->up[dst->n] = 1u;
    dst->n++;
    g->waste.n--;
    g->moved++;
    return 1;
}

/* Waste top onto foundation `f`. */
static inline int sol_waste_found(sol_t *g, int f)
{
    sol_pile_t *dst;
    if (f < 0 || f >= (int)SOL_FOUND_N || g->waste.n == 0u)
        return 0;
    dst = &g->found[f];
    if (!sol_found_ok(&g->waste.c[g->waste.n - 1u], dst))
        return 0;
    dst->c[dst->n] = g->waste.c[g->waste.n - 1u];
    dst->up[dst->n] = 1u;
    dst->n++;
    g->waste.n--;
    g->moved++;
    return 1;
}

/* Draw one card. An empty stock takes the whole waste back, reversed, with
 * no limit on redeals (the 98 default, "Draw one"). */
static inline int sol_draw(sol_t *g)
{
    int i;
    if (g->stock.n > 0u)
    {
        g->waste.c[g->waste.n] = g->stock.c[g->stock.n - 1u];
        g->waste.up[g->waste.n] = 1u;
        g->waste.n++;
        g->stock.n--;
        return 1;
    }
    if (g->waste.n == 0u)
        return 0;
    for (i = (int)g->waste.n - 1; i >= 0; i--) /* bound: SOL_MAX */
    {
        g->stock.c[g->stock.n] = g->waste.c[i];
        g->stock.up[g->stock.n] = 0;
        g->stock.n++;
    }
    g->waste.n = 0;
    return 1;
}

static inline int sol_win(sol_t *g)
{
    int f;
    for (f = 0; f < (int)SOL_FOUND_N; f++) /* bound: SOL_FOUND_N */
        if (g->found[f].n != 13u)
            return 0;
    return 1;
}

/* ---- geometry --------------------------------------------------------- */

/* Cascade step for a column holding n cards: the 98 14px step, compressed
 * once the column is long enough that the last card would leave the
 * client. */
static inline uint32_t sol_step(uint32_t n)
{
    if (n <= 1u)
        return (uint32_t)SOL_TAB_STEP;
    if ((n - 1u) * (uint32_t)SOL_TAB_STEP <= (uint32_t)SOL_TAB_SPAN)
        return (uint32_t)SOL_TAB_STEP;
    return (uint32_t)SOL_TAB_SPAN / (n - 1u);
}

static inline uint32_t sol_tab_x(int col)
{
    return (uint32_t)SOL_TAB_X0 + (uint32_t)col * (uint32_t)SOL_DX;
}

static inline uint32_t sol_tab_y(int col, int idx, uint32_t n)
{
    (void)col; /* the vertical cascade is the same in every column */
    return (uint32_t)SOL_TAB_Y + (uint32_t)idx * sol_step(n);
}

static inline uint32_t sol_found_x(int f)
{
    return (uint32_t)SOL_FOUND_X0 + (uint32_t)f * (uint32_t)SOL_DX;
}

/* Which tableau card is under (x,y): column, card index, or -1. Every card
 * of a column is SOL_TAB_STEP tall except the last, which is a full card;
 * the loop walks down the stack so the top card wins. */
static inline int sol_tab_hit(const sol_t *g, uint32_t x, uint32_t y, int *idx)
{
    int col, i;
    if (y < (uint32_t)SOL_TAB_Y)
        return -1;
    for (col = 0; col < (int)SOL_TAB_N; col++) /* bound: SOL_TAB_N */
    {
        uint32_t cx = sol_tab_x(col);
        if (x < cx || x >= cx + (uint32_t)SOL_CARD_W)
            continue;
        if (g->tab[col].n == 0u)
        {
            /* The empty column is a drop target; there is no card to pick
             * up, so idx points past the (empty) pile. */
            *idx = 0;
            return col;
        }
        for (i = (int)g->tab[col].n - 1; i >= 0; i--) /* bound: SOL_MAX */
        {
            uint32_t cy = sol_tab_y(col, i, g->tab[col].n);
            if (y >= cy && y < cy + (uint32_t)SOL_CARD_H)
            {
                *idx = i;
                return col;
            }
        }
        /* Anywhere else in the column (below the last card) is still the
         * column, which is what makes a click on the felt under a short
         * column drop a selected run there. */
        *idx = (int)g->tab[col].n;
        return col;
    }
    return -1;
}

static inline int sol_rect_hit(uint32_t x, uint32_t y, uint32_t rx, uint32_t ry)
{
    return x >= rx && x < rx + (uint32_t)SOL_CARD_W &&
           y >= ry && y < ry + (uint32_t)SOL_CARD_H;
}

/* ---- interaction ------------------------------------------------------ */

/* One press in client coordinates. Returns 1 when something changed (a
 * move, a draw or a selection), so the caller repaints only on real work. */
static inline int sol_click(sol_t *g, uint32_t x, uint32_t y)
{
    int f, to, idx = 0;
    int sel = g->sel_pile;

    /* Stock: draw. Clicking it also drops any selection. */
    if (sol_rect_hit(x, y, (uint32_t)SOL_STOCK_X, (uint32_t)SOL_TOP_Y))
    {
        g->sel_pile = SOL_SEL_NONE;
        return sol_draw(g);
    }

    /* Waste: with nothing selected it becomes the selection; with something
     * selected it is a destination only through a foundation, so a press
     * here re-selects the waste top. */
    if (sol_rect_hit(x, y, (uint32_t)SOL_WASTE_X, (uint32_t)SOL_TOP_Y))
    {
        if (g->waste.n == 0u)
        {
            g->sel_pile = SOL_SEL_NONE;
            return 0;
        }
        if (sel == SOL_SEL_WASTE)
        {
            g->sel_pile = SOL_SEL_NONE;
            return 1;
        }
        if (sel >= 0)
        {
            /* A tableau card selected, waste clicked: treat it as a failed
             * move and take the waste top instead of leaving a stale
             * selection pointing at the old column. */
            g->sel_pile = SOL_SEL_WASTE;
            g->sel_idx = (int)g->waste.n - 1;
            return 1;
        }
        g->sel_pile = SOL_SEL_WASTE;
        g->sel_idx = (int)g->waste.n - 1;
        return 1;
    }

    /* Foundations: a destination for the selection. */
    for (f = 0; f < (int)SOL_FOUND_N; f++) /* bound: SOL_FOUND_N */
    {
        if (!sol_rect_hit(x, y, sol_found_x(f), (uint32_t)SOL_FOUND_Y))
            continue;
        if (sel == SOL_SEL_WASTE)
        {
            g->sel_pile = SOL_SEL_NONE;
            return sol_waste_found(g, f);
        }
        if (sel >= 0)
        {
            g->sel_pile = SOL_SEL_NONE;
            return sol_move_found(g, sel, g->sel_idx, f);
        }
        return 0;
    }

    /* Tableau. */
    to = sol_tab_hit(g, x, y, &idx);
    if (to < 0)
    {
        /* A press on empty desktop inside the window drops the selection. */
        if (sel != SOL_SEL_NONE)
        {
            g->sel_pile = SOL_SEL_NONE;
            return 1;
        }
        return 0;
    }

    if (sel == SOL_SEL_WASTE)
    {
        g->sel_pile = SOL_SEL_NONE;
        return sol_waste_tab(g, to);
    }
    if (sel >= 0)
    {
        if (sel == to)
        {
            /* Pressing the same column re-picks (or clears) the run. */
            if (g->sel_idx == idx)
            {
                g->sel_pile = SOL_SEL_NONE;
                return 1;
            }
            if (sol_run_ok(&g->tab[to], idx))
            {
                g->sel_idx = idx;
                return 1;
            }
            g->sel_pile = SOL_SEL_NONE;
            return 1;
        }
        {
            int ok;
            int from = sel;
            g->sel_pile = SOL_SEL_NONE;
            ok = sol_move_tab(g, from, g->sel_idx, to);
            if (!ok)
            {
                /* An illegal drop keeps the board, but a press on a face-up
                 * card is also how a new run is picked up. */
                if (sol_run_ok(&g->tab[to], idx))
                {
                    g->sel_pile = to;
                    g->sel_idx = idx;
                }
            }
            return 1;
        }
    }

    /* Nothing selected: pick up this run if it is face up. A face-down card
     * cannot be picked up (98 beeps and does nothing). */
    if (sol_run_ok(&g->tab[to], idx))
    {
        g->sel_pile = to;
        g->sel_idx = idx;
        return 1;
    }
    return 0;
}

/* The 98 double-click shortcut: send a single card to the first foundation
 * that takes it. Used by the keyboard (Space on a selection) and useful for
 * tests of the foundation rule. */
static inline int sol_auto(sol_t *g)
{
    int f;
    if (g->sel_pile == SOL_SEL_WASTE)
    {
        for (f = 0; f < (int)SOL_FOUND_N; f++) /* bound: SOL_FOUND_N */
        {
            if (sol_waste_found(g, f))
            {
                g->sel_pile = SOL_SEL_NONE;
                return 1;
            }
        }
        return 0;
    }
    if (g->sel_pile >= 0)
    {
        for (f = 0; f < (int)SOL_FOUND_N; f++) /* bound: SOL_FOUND_N */
        {
            if (sol_move_found(g, g->sel_pile, g->sel_idx, f))
            {
                g->sel_pile = SOL_SEL_NONE;
                return 1;
            }
        }
    }
    return 0;
}

#endif /* GUI_SOLITAIRE_H */
