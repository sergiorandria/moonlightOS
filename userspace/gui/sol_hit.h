/*
 * sol_hit.h - pile geometry and tableau hit tests.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_HIT_H
#define GUI_SOL_HIT_H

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


#endif /* GUI_SOL_HIT_H */
