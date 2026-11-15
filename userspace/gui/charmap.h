/* userspace/gui/charmap.h - Character Map, the 98 font viewer (window id 7).
 *
 * 98's charmap shows every glyph of a font in a grid, lets you pick one and
 * builds the "Characters to copy" string. This image has exactly one font
 * (the 8x16 UI face, `font_8x16.h`), so there is no font list: the grid is
 * its printable ASCII, 32..127, sixteen to a row - the whole font on one
 * page.
 *
 * COPY REALLY COPIES. This desktop has no system clipboard, so "Copy" sends
 * the collected characters to the console input, which is where a user can
 * paste them anyway: the string lands at the shell prompt exactly as if it
 * had been typed. The display server already owns that path (the Start
 * menu's power rows type their command the same way), so no new privilege
 * is needed - and a character map that only echoed into its own field would
 * be a screenshot, not a program.
 *
 * This header is the model and the geometry: the grid index math, the copy
 * string, and the two buttons. Painting and key routing live in gui_hw.c,
 * so tests/test_apps.c can drive selection and the string on the host.
 *
 * Portable C99, stdint.h only. No allocation, no float, no host calls.
 */
#ifndef GUI_CHARMAP_H
#define GUI_CHARMAP_H

#include <stdint.h>

/* ---- geometry (client pixels, 400x300) --------------------------------- */
#define CM_CLIENT_W 400u
#define CM_CLIENT_H 300u

#define CM_FIRST 32u  /* space */
#define CM_LAST 127u  /* the last code the 8x16 face carries */
#define CM_COLS 16
#define CM_ROWS 6
#define CM_N ((CM_LAST - CM_FIRST) + 1u) /* 96 */

#define CM_CELL_W 22u
#define CM_CELL_H 24u
#define CM_GRID_X 8u
#define CM_GRID_Y 32u
#define CM_GRID_W (CM_COLS * CM_CELL_W) /* 352 */
#define CM_GRID_H (CM_ROWS * CM_CELL_H) /* 144 */

#define CM_LABEL_Y (CM_GRID_Y + CM_GRID_H + 6u) /* 182 */
#define CM_FIELD_X 8u
#define CM_FIELD_Y (CM_LABEL_Y + 16u) /* 198 */
#define CM_FIELD_W (CM_CLIENT_W - 16u) /* 384 */
#define CM_FIELD_H 22u

#define CM_BTN_W 64u
#define CM_BTN_H 22u
#define CM_BTN_Y (CM_CLIENT_H - 10u - CM_BTN_H) /* 268 */
#define CM_BTN_COPY 0
#define CM_BTN_CLEAR 1
#define CM_BTN_N 2
#define CM_BTN_CLEAR_X (CM_CLIENT_W - 8u - CM_BTN_W)            /* 328 */
#define CM_BTN_COPY_X (CM_BTN_CLEAR_X - 8u - CM_BTN_W)          /* 256 */

/* The copy string: the Run dialog's field bound, which is the longest
 * string this desktop's console-typing path carries. */
#define CM_STR_MAX 38

/* Header line above the grid. */
#define CM_HEAD_Y 4u

typedef struct
{
    uint8_t sel;        /* selected cell 0..CM_N-1 */
    uint8_t len;        /* characters collected */
    char text[CM_STR_MAX + 1];
} cm_t;

static inline void cm_init(cm_t *c)
{
    c->sel = 0u;
    c->len = 0u;
    c->text[0] = '\0';
}

/* The character a cell shows. */
static inline char cm_char(uint32_t i)
{
    return (char)(CM_FIRST + (i % CM_N));
}

static inline void cm_cell_rect(uint32_t i, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h)
{
    *x = CM_GRID_X + (i % CM_COLS) * CM_CELL_W;
    *y = CM_GRID_Y + (i / CM_COLS) * CM_CELL_H;
    *w = CM_CELL_W;
    *h = CM_CELL_H;
}

/* Cell under (x,y), or -1. Gaps inside the grid belong to no cell. */
static inline int cm_cell_at(uint32_t x, uint32_t y)
{
    uint32_t cx, cy;
    if (x < CM_GRID_X || y < CM_GRID_Y)
        return -1;
    if (x >= CM_GRID_X + CM_GRID_W || y >= CM_GRID_Y + CM_GRID_H)
        return -1;
    cx = (x - CM_GRID_X) / CM_CELL_W;
    cy = (y - CM_GRID_Y) / CM_CELL_H;
    return (int)(cy * CM_COLS + cx);
}

/* Button under (x,y): CM_BTN_COPY, CM_BTN_CLEAR or -1. */
static inline int cm_button_at(uint32_t x, uint32_t y)
{
    if (y < CM_BTN_Y || y >= CM_BTN_Y + CM_BTN_H)
        return -1;
    if (x >= CM_BTN_COPY_X && x < CM_BTN_COPY_X + CM_BTN_W)
        return CM_BTN_COPY;
    if (x >= CM_BTN_CLEAR_X && x < CM_BTN_CLEAR_X + CM_BTN_W)
        return CM_BTN_CLEAR;
    return -1;
}

/* Append one character. A full string drops the character instead of
 * overrunning the field (the field is what Copy types, so its bound is the
 * real alphabet of this app). */
static inline int cm_append(cm_t *c, char ch)
{
    if (c->len >= (uint8_t)CM_STR_MAX)
        return 0;
    c->text[c->len++] = ch;
    c->text[c->len] = '\0';
    return 1;
}

static inline int cm_backspace(cm_t *c)
{
    if (c->len == 0u)
        return 0;
    c->len--;
    c->text[c->len] = '\0';
    return 1;
}

static inline void cm_clear(cm_t *c)
{
    c->len = 0u;
    c->text[0] = '\0';
}

/* What a press resolved to. */
#define CM_ACT_NONE 0
#define CM_ACT_SELECT 1 /* a grid cell: selection moved AND the char appended */
#define CM_ACT_COPY 2   /* Copy: the caller types the string at the prompt */
#define CM_ACT_CLEAR 3  /* Clear: the string was emptied */

/* One press. A cell press both selects the glyph and appends it, which is
 * 98's double-click shortcut; Enter on the keyboard does the same for the
 * highlighted cell. */
static inline int cm_press(cm_t *c, uint32_t x, uint32_t y)
{
    int cell = cm_cell_at(x, y);
    int btn;
    if (cell >= 0)
    {
        c->sel = (uint8_t)cell;
        (void)cm_append(c, cm_char((uint32_t)cell));
        return CM_ACT_SELECT;
    }
    btn = cm_button_at(x, y);
    if (btn == CM_BTN_COPY)
        return CM_ACT_COPY;
    if (btn == CM_BTN_CLEAR)
    {
        cm_clear(c);
        return CM_ACT_CLEAR;
    }
    return CM_ACT_NONE;
}

/* Arrow movement over the grid, clamped at the edges (no wrap: a grid that
 * wraps makes Right leave the row the user is reading). */
static inline void cm_move(cm_t *c, int dx, int dy)
{
    int col = (int)(c->sel % CM_COLS) + dx;
    int row = (int)(c->sel / CM_COLS) + dy;
    if (col < 0)
        col = 0;
    if (col >= CM_COLS)
        col = CM_COLS - 1;
    if (row < 0)
        row = 0;
    if (row >= CM_ROWS)
        row = CM_ROWS - 1;
    c->sel = (uint8_t)(row * CM_COLS + col);
}

#endif /* GUI_CHARMAP_H */
