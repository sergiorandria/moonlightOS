/*
 * sol_cards.h - card, pile, selection and game state.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_CARDS_H
#define GUI_SOL_CARDS_H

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


#endif /* GUI_SOL_CARDS_H */
