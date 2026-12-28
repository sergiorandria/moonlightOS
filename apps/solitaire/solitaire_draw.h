/*
 * solitaire_draw.h - letterboxed fills, frames, suit marks, slots and cards.
 *
 * Verbatim split from solitaire/main.c; included only by main.c in
 * the solitaire single-TU build. Not standalone: shares app, game,
 * seed and letterbox state defined in earlier unity headers.
 */
#ifndef SOLITAIRE_DRAW_H
#define SOLITAIRE_DRAW_H

static void fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    app_fill(&app, x + sol_ox, y + sol_oy, w, h, rgb);
}

/* A 1 px outline: four fills, which is the cheapest frame the ABI offers. */
static void frame(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    if (w == 0u || h == 0u)
        return;
    fill(x, y, w, 1u, rgb);
    if (h > 1u)
        fill(x, y + h - 1u, w, 1u, rgb);
    if (h > 2u)
    {
        fill(x, y + 1u, 1u, h - 2u, rgb);
        if (w > 1u)
            fill(x + w - 1u, y + 1u, 1u, h - 2u, rgb);
    }
}

/* The 7x8 suit mark, one row at a time: only runs of ink become calls, so
 * the mark costs a handful of rectangles instead of 56 pixels. */
static void suit_glyph(uint32_t x, uint32_t y, uint8_t suit)
{
    const uint8_t *b = sol_suit_bitmap[suit & 3u];
    uint32_t col = sol_suit_color(suit);
    uint32_t r, c;
    for (r = 0; r < 8u; r++) /* bound: 8 */
    {
        c = 0u;
        while (c < 7u) /* bound: 7 */
        {
            if (b[r] & (uint8_t)(0x40u >> c))
            {
                uint32_t start = c;
                while (c < 7u && (b[r] & (uint8_t)(0x40u >> c)) != 0u) /* bound: 7 */
                    c++;
                fill(x + start, y + r, c - start, 1u, col);
            }
            else
                c++;
        }
    }
}

/* An empty pile slot: a sunken green outline, the 98 placeholder. */
static void slot(uint32_t x, uint32_t y)
{
    frame(x, y, SOL_CARD_W, SOL_CARD_H, SOL_SLOT_EDGE);
    frame(x + 1u, y + 1u, SOL_CARD_W - 2u, SOL_CARD_H - 2u, SOL_SLOT_EDGE);
}

/* One card. `sel` draws the navy pick-up frame instead of the grey edge. */
static void card_paint(uint32_t x, uint32_t y, const sol_card_t *c, int up, int sel)
{
    if (!up)
    {
        fill(x, y, SOL_CARD_W, SOL_CARD_H, SOL_CARD_BACK);
        frame(x, y, SOL_CARD_W, SOL_CARD_H, WIN98_HI);
        frame(x + 3u, y + 3u, SOL_CARD_W - 6u, SOL_CARD_H - 6u, WIN98_HI);
        return;
    }
    fill(x, y, SOL_CARD_W, SOL_CARD_H, SOL_CARD_FACE);
    frame(x, y, SOL_CARD_W, SOL_CARD_H, sel ? WIN98_TITLE : SOL_CARD_EDGE);
    if (sel)
        frame(x + 1u, y + 1u, SOL_CARD_W - 2u, SOL_CARD_H - 2u, WIN98_TITLE);
    app_text(&app, x + 2u + sol_ox, y + 3u + sol_oy, sol_rank_label(c->rank), SOL_CARD_W - 2u, sol_suit_color(c->suit));
    suit_glyph(x + 2u, y + 19u, c->suit);
}

#endif /* SOLITAIRE_DRAW_H */
