/*
 * sol_deal.h - PRNG and initial Klondike deal.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_DEAL_H
#define GUI_SOL_DEAL_H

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


#endif /* GUI_SOL_DEAL_H */
