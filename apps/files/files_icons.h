/*
 * files_icons.h - half-size row icon painting.
 *
 * Verbatim split from apps/files/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares window state,
 * explorer model and painting helpers defined in earlier headers.
 */
#ifndef APPS_FILES_ICONS_H
#define APPS_FILES_ICONS_H

/* ---- icons ------------------------------------------------------------- */

/* One pixel of the half-size sample: the top-left of the 2x2 block, else the
 * first non-transparent neighbour. Same rule as icons.h's icon_put, so the
 * row icon is the desktop glyph reduced, not a different drawing. */
static uint32_t icon_px(const char *const *art, uint32_t c, uint32_t r)
{
    uint32_t col = icon_art_px(art, c * 2u, r * 2u);
    if (col == ICON_TRANSPARENT)
        col = icon_art_px(art, c * 2u + 1u, r * 2u);
    if (col == ICON_TRANSPARENT)
        col = icon_art_px(art, c * 2u, r * 2u + 1u);
    if (col == ICON_TRANSPARENT)
        col = icon_art_px(art, c * 2u + 1u, r * 2u + 1u);
    return col;
}

/* A 16x16 icon at (x,y): per row, one fill per run of the same colour.
 * Transparent pixels are skipped, so the background the caller painted
 * (white page or the selection blue) shows through. */
static void icon_at(uint32_t x, uint32_t y, const char *const *art)
{
    uint32_t r;
    for (r = 0; r < 16u; r++) /* bound: 16 */
    {
        uint32_t c = 0u;
        while (c < 16u) /* bound: 16 */
        {
            uint32_t col = icon_px(art, c, r);
            uint32_t start;
            if (col == ICON_TRANSPARENT)
            {
                c++;
                continue;
            }
            start = c;
            while (c < 16u && icon_px(art, c, r) == col) /* bound: 16 */
                c++;
            fill(x + start, y + r, c - start, 1u, col);
        }
    }
}

#endif /* APPS_FILES_ICONS_H */
