/*
 * calc_cells.h - grid cell enumeration and focus ring painting.
 *
 * Verbatim split from calc/main.c; included only by main.c in
 * the calc single-TU build. Not standalone: shares app, calculator,
 * focus and letterbox state defined in earlier unity headers.
 */
#ifndef CALC_CELLS_H
#define CALC_CELLS_H

/* Enumerate the grid exactly as calc.h defines it: the wide zero and the
 * tall equals are one cell each, and their second halves are not cells. */
static int cell_at(int index, int *key, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h)
{
    int row, col, ci = 0;
    for (row = 0; row < CALC_ROWS; row++) /* bound: CALC_ROWS */
    {
        for (col = 0; col < CALC_COLS; col++) /* bound: CALC_COLS */
        {
            int k = calc_cell_key(row, col);
            if (k == CALC_K_NONE)
                continue;
            if (ci == index)
            {
                calc_key_rect(row, col, x, y, w, h);
                *key = k;
                return 1;
            }
            ci++;
        }
    }
    return 0;
}

static int cell_index_of(int key)
{
    int row, col, ci = 0;
    for (row = 0; row < CALC_ROWS; row++) /* bound: CALC_ROWS */
    {
        for (col = 0; col < CALC_COLS; col++) /* bound: CALC_COLS */
        {
            int k = calc_cell_key(row, col);
            if (k == CALC_K_NONE)
                continue;
            if (k == key)
                return ci;
            ci++;
        }
    }
    return -1;
}

/* The 98 focus cue: a one-pixel inner frame, inset past the bevel. */
static void focus_ring(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (w < 8u || h < 8u)
        return;
    app_fill(&app, x + 3u, y + 3u, w - 6u, 1u, WIN98_DARK);
    app_fill(&app, x + 3u, y + h - 4u, w - 6u, 1u, WIN98_DARK);
    app_fill(&app, x + 3u, y + 3u, 1u, h - 6u, WIN98_DARK);
    app_fill(&app, x + w - 4u, y + 3u, 1u, h - 6u, WIN98_DARK);
}

#endif /* CALC_CELLS_H */
