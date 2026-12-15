/* userspace/gui/readback.h - console-capture file readback (model).
 *
 * There is no file-contents service on this desktop: the shell (tid 1)
 * owns the only file table, and apps cannot IPC into it. The read path
 * that exists is the console itself — the display server renders every
 * console glyph, so it can watch its own render stream. A read is:
 * type `cat -x <path>` at the prompt (the shell applet's hex mode),
 * watch the shadow grid for the marker lines, and decode the hex
 * between them. This header is the pure half: find the markers in a
 * row-major character grid and decode. The gui server owns the grid,
 * the typing and the timeout.
 *
 * Portable C99, stdint.h only, no host calls: tests/test_gui.c drives
 * the parser against synthetic grids.
 */
#ifndef GUI_READBACK_H
#define GUI_READBACK_H

#include <stdint.h>

#define RB_BEGIN "<<MOONREAD>>"
#define RB_END "<</MOONREAD" /* followed by ' 0' (ok) or ' 1' (error) */

static inline int rb_hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Does row[start..start+cols) contain pat as a substring? */
static inline int rb_row_contains(const char *row, uint32_t cols, const char *pat)
{
    uint32_t plen = 0, i, j;
    while (pat[plen] != '\0')
        plen++;
    if (plen == 0u || plen > cols)
        return 0;
    for (i = 0; i + plen <= cols; i++) /* bound: cols */
    {
        int eq = 1;
        for (j = 0; j < plen; j++) /* bound: marker length */
        {
            if (row[i + j] != pat[j])
            {
                eq = 0;
                break;
            }
        }
        if (eq)
            return 1;
    }
    return 0;
}

/* Scan a rows x cols row-major grid for one complete readback.
 * Returns 1 and sets *out_len when the hex decoded (status 0), 0 when the
 * end marker reports an error (status 1, nothing decoded), and -1 while
 * no complete marker pair is present yet. Hex chars are collected from
 * the rows strictly between the markers (spaces ignored); an odd nibble
 * count or output past cap reads as incomplete (-1) rather than partial
 * garbage — the caller times out and reports an error instead. */
static inline int rb_scan(const char *grid, uint32_t rows, uint32_t cols,
                          uint8_t *out, uint32_t cap, uint32_t *out_len)
{
    uint32_t r, begin = rows, end = rows, i;
    int hi = -1;
    uint32_t n = 0;

    if (!grid || !out || !out_len || cols == 0u)
        return -1;
    *out_len = 0;
    for (r = 0; r < rows; r++) /* bound: grid rows */
    {
        const char *row = grid + r * cols;
        if (begin == rows && rb_row_contains(row, cols, RB_BEGIN))
            begin = r;
        else if (begin != rows && rb_row_contains(row, cols, RB_END))
        {
            end = r;
            break;
        }
    }
    if (end == rows)
        return -1;

    /* Status digit: the char after "<</MOONREAD " on the end row. */
    {
        const char *row = grid + end * cols;
        uint32_t plen = 0, k, at = cols;
        while (RB_END[plen] != '\0')
            plen++;
        for (k = 0; k + plen <= cols; k++) /* bound: cols */
        {
            uint32_t j;
            int eq = 1;
            for (j = 0; j < plen; j++)
            {
                if (row[k + j] != RB_END[j])
                {
                    eq = 0;
                    break;
                }
            }
            if (eq)
            {
                at = k + plen;
                break;
            }
        }
        if (at == cols)
            return -1;
        while (at < cols && row[at] == ' ')
            at++;
        if (at < cols && row[at] == '1')
            return 0;
        if (at >= cols || row[at] != '0')
            return -1;
    }

    for (r = begin + 1u; r < end; r++) /* bound: grid rows */
    {
        const char *row = grid + r * cols;
        for (i = 0; i < cols; i++) /* bound: cols */
        {
            int v = rb_hexval(row[i]);
            if (v < 0)
                continue;
            if (hi < 0)
            {
                hi = v;
            }
            else
            {
                if (n >= cap)
                    return -1;
                out[n++] = (uint8_t)((hi << 4) | v);
                hi = -1;
            }
        }
    }
    if (hi >= 0)
        return -1; /* odd nibble: the stream was cut mid-line */
    *out_len = n;
    return 1;
}

#endif /* GUI_READBACK_H */
