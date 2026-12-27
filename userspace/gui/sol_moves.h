/*
 * sol_moves.h - top-card, flip, tableau, foundation and waste moves.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_MOVES_H
#define GUI_SOL_MOVES_H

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

#endif /* GUI_SOL_MOVES_H */
