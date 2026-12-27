/*
 * sol_art.h - card face palette, suit bitmaps and rank labels.
 *
 * Verbatim split from solitaire.h; included only by that header. Not
 * standalone: shares card state, rules and geometry defined in earlier
 * unity headers.
 */
#ifndef GUI_SOL_ART_H
#define GUI_SOL_ART_H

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


#endif /* GUI_SOL_ART_H */
