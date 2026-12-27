/*
 * ex_geometry.h - client-local layout, hit tests and row metrics.
 *
 * Verbatim split from explorer.h; included only by that header. Not
 * standalone: shares the node model and geometry defined in earlier
 * unity headers.
 */
#ifndef EX_GEOMETRY_H
#define EX_GEOMETRY_H

/* ---- window geometry (client-local) ------------------------------------ *
 * One layout for both windows: toolbar, address strip, column header, rows,
 * status bar. Every hit-test below reads these, so paint and input can never
 * disagree about where a row is. */
#define EX_CLIENT_W 378u /* outer 384 - 2 x CHROME_BORDER */
#define EX_CLIENT_H 221u /* outer 248 - CHROME_H - CHROME_BORDER */

/* Default outer positions. One app owns both windows, so where they first
 * appear is part of the shared geometry: the app passes these to the server
 * and the hosted fallback uses them for its panels. */
#define EX_WIN_X 296u
#define EX_WIN_Y 132u
#define TR_WIN_X 88u
#define TR_WIN_Y 156u

#define EX_TOOLBAR_H 26u
#define EX_ADDRESS_H 20u
#define EX_HEADER_H 18u
#define EX_STATUS_H 18u
#define EX_ROW_H 20u

#define EX_ROWS_Y (EX_TOOLBAR_H + EX_ADDRESS_H + EX_HEADER_H) /* 64 */
#define EX_ROWS 6u                                            /* default client */
#define EX_ROWS_H (EX_ROWS * EX_ROW_H)                        /* 120 */
#define EX_STATUS_Y (EX_CLIENT_H - EX_STATUS_H)               /* 203 */

/* Dynamic geometry for a resized client. The band above the rows and the
 * status strip are fixed; the list itself grows or shrinks by whole rows,
 * exactly as a 98 list view does when its window is dragged. */
static inline uint32_t ex_status_y(uint32_t ch)
{
    return ch > EX_STATUS_H ? ch - EX_STATUS_H : 0u;
}

static inline uint32_t ex_rows(uint32_t ch)
{
    uint32_t sy = ex_status_y(ch);
    return sy > EX_ROWS_Y ? (sy - EX_ROWS_Y) / EX_ROW_H : 0u;
}

static inline int ex_row_at_client(uint32_t ly, uint32_t ch)
{
    if (ly < EX_ROWS_Y)
        return -1;
    if ((ly - EX_ROWS_Y) / EX_ROW_H >= ex_rows(ch))
        return -1;
    return (int)((ly - EX_ROWS_Y) / EX_ROW_H);
}

/* Toolbar buttons: 0 Back, 1 Up, 2 Delete. */
#define EX_BTN_BACK 0
#define EX_BTN_UP 1
#define EX_BTN_DEL 2
#define EX_BTN_N 3
#define EX_BTN_W 56u
#define EX_BTN_H 20u
#define EX_BTN_Y 3u
#define EX_BTN_GAP 4u
#define EX_BTN_X0 4u

static inline uint32_t ex_btn_x(uint32_t i)
{
    return EX_BTN_X0 + i * (EX_BTN_W + EX_BTN_GAP);
}

static inline int ex_btn_at(uint32_t lx, uint32_t ly)
{
    uint32_t i;
    if (ly < EX_BTN_Y || ly >= EX_BTN_Y + EX_BTN_H)
        return -1;
    for (i = 0; i < (uint32_t)EX_BTN_N; i++) /* bound: EX_BTN_N */
    {
        uint32_t x = ex_btn_x(i);
        if (lx >= x && lx < x + EX_BTN_W)
            return (int)i;
    }
    return -1;
}

/* Row under a client-local point, or -1 (address strip, header, status). */
static inline int ex_row_at(uint32_t ly)
{
    if (ly < EX_ROWS_Y || ly >= EX_ROWS_Y + EX_ROWS_H)
        return -1;
    return (int)((ly - EX_ROWS_Y) / EX_ROW_H);
}

/* ---- Trash geometry ---------------------------------------------------- *
 * Same top strip, but the toolbar holds Restore + Empty. */
#define TR_CLIENT_W 314u
#define TR_CLIENT_H 173u
#define TR_ROWS_Y (EX_TOOLBAR_H + EX_HEADER_H) /* 44: no address bar */
#define TR_ROWS 5u
#define TR_ROWS_H (TR_ROWS * EX_ROW_H)
#define TR_STATUS_Y (TR_CLIENT_H - EX_STATUS_H)

static inline uint32_t tr_status_y(uint32_t ch)
{
    return ch > EX_STATUS_H ? ch - EX_STATUS_H : 0u;
}

static inline uint32_t tr_rows(uint32_t ch)
{
    uint32_t sy = tr_status_y(ch);
    return sy > TR_ROWS_Y ? (sy - TR_ROWS_Y) / EX_ROW_H : 0u;
}

static inline int tr_row_at_client(uint32_t ly, uint32_t ch)
{
    if (ly < TR_ROWS_Y)
        return -1;
    if ((ly - TR_ROWS_Y) / EX_ROW_H >= tr_rows(ch))
        return -1;
    return (int)((ly - TR_ROWS_Y) / EX_ROW_H);
}

#define TR_BTN_N 2
#define TR_BTN_RESTORE 0
#define TR_BTN_EMPTY 1
#define TR_BTN_W 64u

static inline uint32_t tr_btn_x(uint32_t i)
{
    return EX_BTN_X0 + i * (TR_BTN_W + EX_BTN_GAP);
}

static inline int tr_btn_at(uint32_t lx, uint32_t ly)
{
    uint32_t i;
    if (ly < EX_BTN_Y || ly >= EX_BTN_Y + EX_BTN_H)
        return -1;
    for (i = 0; i < (uint32_t)TR_BTN_N; i++) /* bound: TR_BTN_N */
    {
        uint32_t x = tr_btn_x(i);
        if (lx >= x && lx < x + TR_BTN_W)
            return (int)i;
    }
    return -1;
}

static inline int tr_row_at(uint32_t ly)
{
    if (ly < TR_ROWS_Y || ly >= TR_ROWS_Y + TR_ROWS_H)
        return -1;
    return (int)((ly - TR_ROWS_Y) / EX_ROW_H);
}

#endif /* EX_GEOMETRY_H */
