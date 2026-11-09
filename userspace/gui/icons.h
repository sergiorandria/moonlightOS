/* userspace/gui/icons.h - Desktop icon layout (S4e).
 *
 * One column of cells pinned to the desktop's right edge, clear of the
 * console frame (which ends before ICON_X) and of the "MoonlightOS" brand
 * line above ICON_Y0. Cell geometry is shared by the code that PAINTS an
 * icon and the code that hit-tests it, exactly like chrome.h does for the
 * window chrome.
 *
 * Portable C99, stdint.h only, no LFB: tests/test_gui.c checks the cells.
 */
#ifndef GUI_ICONS_H
#define GUI_ICONS_H

#include <stdint.h>
#include "chrome.h"
#include "rect.h"

#define ICON_N 1
#define ICON_CELL_W 96
#define ICON_CELL_H 76
#define ICON_GAP 6
#define ICON_X ((uint32_t)GUI_W - (uint32_t)ICON_CELL_W - 6u)
#define ICON_Y0 36u

/* Glyph box: a 32x32 monitor centred at the top of the cell. */
#define ICON_GLYPH 32u
#define ICON_GLYPH_TOP 4u
/* Label: 4 px inset, 8 px per glyph, one row under the glyph. */
#define ICON_LABEL_INSET 4u
#define ICON_LABEL_TOP 42u

static inline int icon_id_ok(uint32_t i)
{
    return i < (uint32_t)ICON_N;
}

static inline uint32_t icon_x(uint32_t i)
{
    (void)i; /* single column */
    return ICON_X;
}

static inline uint32_t icon_y(uint32_t i)
{
    return ICON_Y0 + i * ((uint32_t)ICON_CELL_H + (uint32_t)ICON_GAP);
}

static inline uint32_t icon_glyph_x(uint32_t i)
{
    return icon_x(i) + ((uint32_t)ICON_CELL_W - ICON_GLYPH) / 2u;
}

static inline uint32_t icon_glyph_y(uint32_t i)
{
    return icon_y(i) + ICON_GLYPH_TOP;
}

static inline uint32_t icon_label_x(uint32_t i)
{
    return icon_x(i) + ICON_LABEL_INSET;
}

static inline uint32_t icon_label_y(uint32_t i)
{
    return icon_y(i) + ICON_LABEL_TOP;
}

/* Index of the icon cell containing (px,py), or -1 for the wallpaper. */
static inline int icon_hit(uint32_t px, uint32_t py)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)ICON_N; i++) /* bound: ICON_N */
    {
        uint32_t x = icon_x(i), y = icon_y(i);
        if (px >= x && px < x + (uint32_t)ICON_CELL_W && py >= y && py < y + (uint32_t)ICON_CELL_H)
            return (int)i;
    }
    return -1;
}

#endif /* GUI_ICONS_H */
