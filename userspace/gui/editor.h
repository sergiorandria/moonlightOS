/* userspace/gui/editor.h - Notepad document model (window id 1).
 *
 * A fixed page of ED_ROWS lines, each up to ED_LINE_MAX characters, plus a
 * caret (row, col). Line-oriented on purpose: the whole document is one
 * screen, so there is no scrolling, no allocation and no reflow - the painter
 * walks the same arrays the editor mutates, and a keypress only touches the
 * line under the caret.
 *
 * Editing follows the Win98 Notepad rules a user already knows: typing
 * inserts at the caret and pushes the rest of the line right (refused at
 * ED_LINE_MAX, it never silently drops a character), Backspace at column 0
 * joins the line onto the previous one, Delete at the end of a line pulls the
 * next one up, and Enter splits the line. The document is capped, so every
 * operation is bounded: no operation loops over more than ED_ROWS lines or
 * ED_LINE_MAX columns, which is what makes it safe in the display server.
 *
 * Portable C99, stdint.h and stddef.h only, no host calls: tests/test_gui.c
 * drives every operation on the host.
 */
#ifndef GUI_EDITOR_H
#define GUI_EDITOR_H

#include <stddef.h>
#include <stdint.h>

/* One screen of text. 48 columns x 12 rows at an 8x16 cell is 384x192 px of
 * page, which fits the 400x300 client cap of the surface arena beside the
 * toolbar and the status line. */
#define ED_COLS 48
#define ED_ROWS 12
#define ED_LINES ED_ROWS /* a whole line is always visible: no scrolling */
#define ED_LINE_MAX ED_COLS

/* Client layout (the window is this plus the 98 frame). */
#define ED_TOOLBAR_H 20   /* Save button strip */
#define ED_STATUS_H 17  /* 1 px top edge + the 16 px text row */
#define ED_PAD_X 4u       /* page inset left of column 0 */
#define ED_PAD_Y 2u       /* page inset above row 0 */
#define ED_CELL_W 8
#define ED_CELL_H 16
#define ED_CLIENT_W (ED_COLS * ED_CELL_W + 2 * (int)ED_PAD_X)
/* The page is PAD_Y + ROWS rows tall, so the status strip starts where the
 * last row ends. Sizing it as TOOLBAR + ROWS only (the old bound) let a full
 * page overdraw the status bar by the top inset. */
#define ED_PAGE_H (ED_PAD_Y + ED_ROWS * ED_CELL_H)
#define ED_CLIENT_H (ED_TOOLBAR_H + ED_PAGE_H + ED_STATUS_H)

/* Toolbar button: one raised "Save" the painter and the hit test share. */
#define ED_SAVE_X 4u
#define ED_SAVE_Y 2u
#define ED_SAVE_W 44u
#define ED_SAVE_H 16u

typedef struct
{
    char line[ED_LINES][ED_LINE_MAX + 1]; /* NUL-terminated, len bytes used */
    uint8_t len[ED_LINES];
    uint8_t row; /* caret */
    uint8_t col;
    uint8_t used;  /* number of lines the caret may move into (1..ED_LINES) */
    uint8_t dirty; /* edits since the last save */
} ed_t;

static inline int ed_row_ok(const ed_t *e, uint32_t r) { return e && r < (uint32_t)e->used; }

/* Empty one-line document with the caret at home. */
static inline void ed_init(ed_t *e)
{
    uint32_t r;
    for (r = 0; r < (uint32_t)ED_LINES; r++)
    {
        e->line[r][0] = '\0';
        e->len[r] = 0u;
    }
    e->row = 0u;
    e->col = 0u;
    e->used = 1u;
    e->dirty = 0u;
}

/* Line length, clamped to the stored bound (a caller cannot index past the
 * page with a corrupt len). */
static inline uint32_t ed_len(const ed_t *e, uint32_t r)
{
    if (r >= (uint32_t)ED_LINES)
        return 0u;
    return e->len[r] <= ED_LINE_MAX ? (uint32_t)e->len[r] : (uint32_t)ED_LINE_MAX;
}

/* Total characters in the document (newlines not counted): the status line. */
static inline uint32_t ed_chars(const ed_t *e)
{
    uint32_t r, n = 0u;
    for (r = 0; r < (uint32_t)e->used; r++) /* bound: ED_LINES */
        n += ed_len(e, r);
    return n;
}

/* 1 when the page holds nothing but empty lines. */
static inline int ed_empty(const ed_t *e)
{
    uint32_t r;
    for (r = 0; r < (uint32_t)ED_LINES; r++) /* bound: ED_LINES */
        if (ed_len(e, r) != 0u)
            return 0;
    return 1;
}

/* Insert at the caret. Refused (returns 0) when the line is full or the
 * character is not printable ASCII, so a key can never write past the page. */
static inline int ed_insert(ed_t *e, char ch)
{
    uint32_t r = e->row, col = e->col, n = ed_len(e, r), i;
    if (ch < ' ' || ch > '~')
        return 0;
    if (n >= (uint32_t)ED_LINE_MAX || col > n)
        return 0;
    for (i = n; i > col; i--) /* bound: ED_LINE_MAX */
        e->line[r][i] = e->line[r][i - 1u];
    e->line[r][col] = ch;
    e->line[r][n + 1u] = '\0';
    e->len[r] = (uint8_t)(n + 1u);
    e->col = (uint8_t)(col + 1u);
    e->dirty = 1u;
    return 1;
}

/* Enter: split the caret line at the caret. The document keeps at most
 * ED_LINES lines; a full page refuses the new line rather than eating text. */
static inline int ed_newline(ed_t *e)
{
    uint32_t r = e->row, col = e->col, n = ed_len(e, r), i, k;
    if (e->used >= (uint32_t)ED_LINES)
        return 0;
    for (i = (uint32_t)e->used; i > r + 1u; i--) /* bound: ED_LINES */
    {
        for (k = 0; k <= ed_len(e, i - 1u); k++) /* bound: ED_LINE_MAX+1 */
            e->line[i][k] = e->line[i - 1u][k];
        e->len[i] = e->len[i - 1u];
    }
    /* Tail of the split line moves down; the caret line keeps its head. */
    k = 0u;
    for (i = col; i < n; i++) /* bound: ED_LINE_MAX */
        e->line[r + 1u][k++] = e->line[r][i];
    e->line[r + 1u][k] = '\0';
    e->len[r + 1u] = (uint8_t)k;
    e->line[r][col] = '\0';
    e->len[r] = (uint8_t)col;
    e->used = (uint8_t)(e->used + 1u);
    e->row = (uint8_t)(r + 1u);
    e->col = 0u;
    e->dirty = 1u;
    return 1;
}

/* Backspace: delete before the caret, joining the previous line when the
 * caret is at column 0 (only if the merged line fits the column bound). */
static inline int ed_backspace(ed_t *e)
{
    uint32_t r = e->row, col = e->col, n, i, k;
    if (col > 0u)
    {
        n = ed_len(e, r);
        for (i = col - 1u; i < n; i++) /* bound: ED_LINE_MAX */
            e->line[r][i] = e->line[r][i + 1u];
        e->len[r] = (uint8_t)(n - 1u);
        e->col = (uint8_t)(col - 1u);
        e->dirty = 1u;
        return 1;
    }
    if (r == 0u)
        return 0;
    {
        uint32_t prev = r - 1u, pn = ed_len(e, prev), cn = ed_len(e, r);
        if (pn + cn > (uint32_t)ED_LINE_MAX)
            return 0;
        k = pn;
        for (i = 0; i < cn; i++) /* bound: ED_LINE_MAX */
            e->line[prev][k++] = e->line[r][i];
        e->line[prev][k] = '\0';
        e->len[prev] = (uint8_t)k;
        for (i = r; i + 1u < (uint32_t)e->used; i++) /* bound: ED_LINES */
        {
            uint32_t m;
            for (m = 0; m <= ed_len(e, i + 1u); m++) /* bound: ED_LINE_MAX+1 */
                e->line[i][m] = e->line[i + 1u][m];
            e->len[i] = e->len[i + 1u];
        }
        e->line[e->used - 1u][0] = '\0';
        e->len[e->used - 1u] = 0u;
        e->used = (uint8_t)(e->used - 1u);
        e->row = (uint8_t)prev;
        e->col = (uint8_t)pn;
        e->dirty = 1u;
        return 1;
    }
}

/* Delete: remove the character under the caret, or pull the next line up
 * when the caret sits at the end of a line. */
static inline int ed_delete(ed_t *e)
{
    uint32_t r = e->row, col = e->col, n = ed_len(e, r), i, k;
    if (col < n)
    {
        for (i = col; i + 1u < n; i++) /* bound: ED_LINE_MAX */
            e->line[r][i] = e->line[r][i + 1u];
        e->len[r] = (uint8_t)(n - 1u);
        e->line[r][n - 1u] = '\0';
        e->dirty = 1u;
        return 1;
    }
    if (r + 1u >= (uint32_t)e->used)
        return 0;
    {
        uint32_t nn = ed_len(e, r + 1u);
        if (n + nn > (uint32_t)ED_LINE_MAX)
            return 0;
        k = n;
        for (i = 0; i < nn; i++) /* bound: ED_LINE_MAX */
            e->line[r][k++] = e->line[r + 1u][i];
        e->line[r][k] = '\0';
        e->len[r] = (uint8_t)k;
        for (i = r + 1u; i + 1u < (uint32_t)e->used; i++) /* bound: ED_LINES */
        {
            uint32_t m;
            for (m = 0; m <= ed_len(e, i + 1u); m++) /* bound: ED_LINE_MAX+1 */
                e->line[i][m] = e->line[i + 1u][m];
            e->len[i] = e->len[i + 1u];
        }
        e->line[e->used - 1u][0] = '\0';
        e->len[e->used - 1u] = 0u;
        e->used = (uint8_t)(e->used - 1u);
        e->dirty = 1u;
        return 1;
    }
}

/* Caret motion. Up/Down keep the column where it exists and clamp at the end
 * of a shorter line (Notepad's rule), Left/Right cross line boundaries. */
static inline void ed_left(ed_t *e)
{
    if (e->col > 0u)
        e->col = (uint8_t)(e->col - 1u);
    else if (e->row > 0u)
    {
        e->row = (uint8_t)(e->row - 1u);
        e->col = (uint8_t)ed_len(e, e->row);
    }
}

static inline void ed_right(ed_t *e)
{
    uint32_t n = ed_len(e, e->row);
    if (e->col < n)
        e->col = (uint8_t)(e->col + 1u);
    else if ((uint32_t)e->row + 1u < (uint32_t)e->used)
    {
        e->row = (uint8_t)(e->row + 1u);
        e->col = 0u;
    }
}

static inline void ed_up(ed_t *e)
{
    if (e->row > 0u)
    {
        uint32_t n;
        e->row = (uint8_t)(e->row - 1u);
        n = ed_len(e, e->row);
        if (e->col > n)
            e->col = (uint8_t)n;
    }
}

static inline void ed_down(ed_t *e)
{
    if ((uint32_t)e->row + 1u < (uint32_t)e->used)
    {
        uint32_t n;
        e->row = (uint8_t)(e->row + 1u);
        n = ed_len(e, e->row);
        if (e->col > n)
            e->col = (uint8_t)n;
    }
}

static inline void ed_home(ed_t *e) { e->col = 0u; }

static inline void ed_end(ed_t *e) { e->col = (uint8_t)ed_len(e, e->row); }

/* Place the caret from a click: the row is clamped into the document (a
 * press below the last line lands on it) and the column at the end of the
 * clicked line (a press past the text lands after it). */
static inline void ed_place(ed_t *e, uint32_t row, uint32_t col)
{
    if (row >= (uint32_t)e->used)
        row = (uint32_t)e->used - 1u;
    e->row = (uint8_t)row;
    if (col > ed_len(e, row))
        col = ed_len(e, row);
    e->col = (uint8_t)col;
}

/* 1 when the pointer is on the toolbar's Save button (client-local px). */
static inline int ed_save_hit(uint32_t lx, uint32_t ly)
{
    return lx >= ED_SAVE_X && lx < ED_SAVE_X + ED_SAVE_W && ly >= ED_SAVE_Y && ly < ED_SAVE_Y + ED_SAVE_H;
}

/* 1 when the pointer is on the text page of a cw x ch client; row/col are
 * the cell under it. The document is still ED_COLS x ED_ROWS cells, but a
 * resized window has more white page around it: a press anywhere on the page
 * reports its cell and ed_place() clamps it onto the document. */
static inline int ed_page_hit_client(uint32_t lx, uint32_t ly, uint32_t cw, uint32_t ch,
                                     uint32_t *row, uint32_t *col)
{
    uint32_t x0 = ED_PAD_X, y0 = (uint32_t)ED_TOOLBAR_H + ED_PAD_Y;
    uint32_t y1 = ch > (uint32_t)ED_STATUS_H ? ch - (uint32_t)ED_STATUS_H : 0u;
    if (cw <= x0 || y1 <= y0)
        return 0;
    if (lx < x0 || ly < y0 || lx >= cw || ly >= y1)
        return 0;
    if (row)
        *row = (ly - y0) / ED_CELL_H;
    if (col)
        *col = (lx - x0) / ED_CELL_W;
    return 1;
}

/* The same test at the app's default client size. */
static inline int ed_page_hit(uint32_t lx, uint32_t ly, uint32_t *row, uint32_t *col)
{
    return ed_page_hit_client(lx, ly, (uint32_t)ED_CLIENT_W, (uint32_t)ED_CLIENT_H,
                              row, col);
}

/* Text byte at document offset `off` counting newlines between lines, or -1
 * past the end. This is the save path's view of the document: the server
 * serialises the page itself, so nothing outside this header can disagree
 * about where a line ends. */
static inline int ed_byte(const ed_t *e, uint32_t off, uint32_t *pos)
{
    uint32_t r;
    for (r = 0; r < (uint32_t)e->used; r++) /* bound: ED_LINES */
    {
        uint32_t n = ed_len(e, r);
        if (r > 0u)
        {
            if (off == 0u)
                return '\n';
            off--;
        }
        if (off < n)
        {
            if (pos)
                *pos = off;
            return (int)(unsigned char)e->line[r][off];
        }
        off -= n;
    }
    return -1;
}

/* Document byte length including the newlines between lines. */
static inline uint32_t ed_bytes(const ed_t *e)
{
    uint32_t n = ed_chars(e);
    return e->used > 0u ? n + (uint32_t)e->used - 1u : n;
}

#endif /* GUI_EDITOR_H */
