/*
 * sol_auto.h - double-click auto-to-foundation shortcut.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_AUTO_H
#define GUI_SOL_AUTO_H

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

#endif /* GUI_SOL_AUTO_H */
