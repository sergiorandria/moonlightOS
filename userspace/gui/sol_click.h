/*
 * sol_click.h - client click dispatch.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_CLICK_H
#define GUI_SOL_CLICK_H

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

#endif /* GUI_SOL_CLICK_H */
