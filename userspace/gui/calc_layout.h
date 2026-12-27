/*
 * calc_layout.h - key identifiers, grid layout and hit tests.
 *
 * Verbatim split from calc.h; included only by that header. Not
 * standalone: shares the value model, layout and arithmetic helpers
 * defined in earlier unity headers.
 */
#ifndef CALC_LAYOUT_H
#define CALC_LAYOUT_H

/* ---- keys -------------------------------------------------------------- */

#define CALC_K_D0 0
#define CALC_K_D1 1
#define CALC_K_D2 2
#define CALC_K_D3 3
#define CALC_K_D4 4
#define CALC_K_D5 5
#define CALC_K_D6 6
#define CALC_K_D7 7
#define CALC_K_D8 8
#define CALC_K_D9 9
#define CALC_K_C 10
#define CALC_K_CE 11
#define CALC_K_BACK 12
#define CALC_K_NEG 13
#define CALC_K_SQRT 14
#define CALC_K_PCT 15
#define CALC_K_INV 16
#define CALC_K_ADD 17
#define CALC_K_SUB 18
#define CALC_K_MUL 19
#define CALC_K_DIV 20
#define CALC_K_DOT 21
#define CALC_K_EQ 22
#define CALC_K_N 23

/* ---- layout ------------------------------------------------------------ */

#define CALC_COLS 5
#define CALC_ROWS 5
#define CALC_KEY_W 34u
#define CALC_KEY_H 24u
#define CALC_GAP 4u
#define CALC_PAD 6u
#define CALC_DISPLAY_H 28u

#define CALC_GRID_W (CALC_COLS * CALC_KEY_W + (CALC_COLS - 1) * CALC_GAP)
#define CALC_CLIENT_W (CALC_PAD * 2u + CALC_GRID_W)
#define CALC_CLIENT_H (CALC_PAD * 2u + CALC_DISPLAY_H + CALC_GAP + CALC_ROWS * CALC_KEY_H + (CALC_ROWS - 1) * CALC_GAP)

/* The key in each grid cell. '=' owns (−1) row 3's column 4 continues into
 * row 4, and '0' owns column 1 of row 4; those cells are CALC_K_NONE here
 * and the painter/hit test skip them. */
#define CALC_K_NONE (-1)

static inline int calc_cell_key(int row, int col)
{
    static const int8_t grid[CALC_ROWS][CALC_COLS] = {
        {CALC_K_C, CALC_K_CE, CALC_K_BACK, CALC_K_NEG, CALC_K_SQRT},
        {CALC_K_D7, CALC_K_D8, CALC_K_D9, CALC_K_DIV, CALC_K_PCT},
        {CALC_K_D4, CALC_K_D5, CALC_K_D6, CALC_K_MUL, CALC_K_INV},
        {CALC_K_D1, CALC_K_D2, CALC_K_D3, CALC_K_SUB, CALC_K_EQ},
        {CALC_K_D0, CALC_K_NONE, CALC_K_DOT, CALC_K_ADD, CALC_K_NONE},
    };
    if (row < 0 || row >= CALC_ROWS || col < 0 || col >= CALC_COLS)
        return CALC_K_NONE;
    return grid[row][col];
}

static inline uint32_t calc_key_x(int col)
{
    return CALC_PAD + (uint32_t)col * (CALC_KEY_W + CALC_GAP);
}

static inline uint32_t calc_key_y(int row)
{
    return CALC_PAD + CALC_DISPLAY_H + CALC_GAP + (uint32_t)row * (CALC_KEY_H + CALC_GAP);
}

/* Cell rectangle, widened for the two spanning keys. */
static inline void calc_key_rect(int row, int col, uint32_t *x, uint32_t *y,
                                 uint32_t *w, uint32_t *h)
{
    int k = calc_cell_key(row, col);
    *x = calc_key_x(col);
    *y = calc_key_y(row);
    *w = CALC_KEY_W;
    *h = CALC_KEY_H;
    if (k == CALC_K_D0)
        *w = 2u * CALC_KEY_W + CALC_GAP;
    if (k == CALC_K_EQ)
        *h = 2u * CALC_KEY_H + CALC_GAP;
}

/* Key under a client-local point, or CALC_K_NONE. The gaps between buttons
 * are dead space - a press there does nothing, as in 98. */
static inline int calc_key_at(uint32_t lx, uint32_t ly)
{
    int col, row;
    uint32_t x, y, w, h;
    if (lx < CALC_PAD || ly < calc_key_y(0))
        return CALC_K_NONE;

    for (row = 0; row < CALC_ROWS; row++) /* bound: CALC_ROWS */
    {
        for (col = 0; col < CALC_COLS; col++) /* bound: CALC_COLS */
        {
            if (calc_cell_key(row, col) == CALC_K_NONE && !(row == 4 && col == 1))
                continue;
            if (row == 4 && col == 1)
                continue; /* the second half of the wide zero */
            calc_key_rect(row, col, &x, &y, &w, &h);
            if (lx >= x && lx < x + w && ly >= y && ly < y + h)
                return calc_cell_key(row, col);
        }
    }
    /* The '=' key's second row: row 4, column 4 is CALC_K_NONE in the grid
     * but is painted and clickable as part of the tall equals. */
    {
        int k = calc_cell_key(3, 4);
        calc_key_rect(3, 4, &x, &y, &w, &h);
        if (k == CALC_K_EQ && lx >= x && lx < x + w && ly >= y && ly < y + h)
            return CALC_K_EQ;
    }
    return CALC_K_NONE;
}

#endif /* CALC_LAYOUT_H */
