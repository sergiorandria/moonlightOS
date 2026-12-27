/*
 * sol_draw.h - stock draw, waste recycle and win check.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_DRAW_H
#define GUI_SOL_DRAW_H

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

#endif /* GUI_SOL_DRAW_H */
