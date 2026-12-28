/*
 * mines_glyphs.h - mine, flag and wrong-flag cross glyphs.
 *
 * Verbatim split from mines/main.c; included only by main.c in
 * the mines single-TU build. Not standalone: shares app, game and
 * letterbox state defined in earlier unity headers.
 */
#ifndef MINES_GLYPHS_H
#define MINES_GLYPHS_H

/* The mine itself: a black 8x8 blob with four spikes. */
static void draw_mine(uint32_t x, uint32_t y)
{
    app_fill(&app, x + 3u, y + 3u, 6u, 6u, WIN98_DARK);
    app_fill(&app, x + 4u, y + 2u, 4u, 8u, WIN98_DARK);
    app_fill(&app, x + 2u, y + 4u, 8u, 4u, WIN98_DARK);
    app_fill(&app, x + 5u, y + 4u, 2u, 2u, WIN98_HI);
}

/* A planted flag: red triangle on a black pole. */
static void draw_flag(uint32_t x, uint32_t y)
{
    app_fill(&app, x + 4u, y + 2u, 1u, 8u, WIN98_DARK);
    app_fill(&app, x + 2u, y + 9u, 6u, 1u, WIN98_DARK);
    app_fill(&app, x + 5u, y + 2u, 4u, 1u, WIN98_FLAG_RED);
    app_fill(&app, x + 5u, y + 3u, 3u, 1u, WIN98_FLAG_RED);
    app_fill(&app, x + 5u, y + 4u, 2u, 1u, WIN98_FLAG_RED);
    app_fill(&app, x + 5u, y + 5u, 1u, 1u, WIN98_FLAG_RED);
}

/* A red cross over a flag that did not sit on a mine. */
static void draw_cross(uint32_t x, uint32_t y)
{
    uint32_t i;
    for (i = 0; i < 8u; i++) /* bound: 8 */
    {
        app_fill(&app, x + i, y + i, 1u, 1u, 0xFF0000u);
        app_fill(&app, x + 7u - i, y + i, 1u, 1u, 0xFF0000u);
    }
}

#endif /* MINES_GLYPHS_H */
