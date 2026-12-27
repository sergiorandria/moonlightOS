/*
 * sol_rules.h - tableau and foundation placement rules.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_RULES_H
#define GUI_SOL_RULES_H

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


#endif /* GUI_SOL_RULES_H */
