/* userspace/gui/panel.h - Server panel content geometry (S4e).
 *
 * The display server owns the My Computer surface, so it also owns that
 * panel's content: the facts block, a rule, and one row of wallpaper
 * swatches. Paint and hit-test read the same numbers here, so a swatch can
 * never be drawn one place and clicked in another.
 *
 * Client coordinates only (0,0 = the panel's client origin); the caller
 * subtracts the frame origin, exactly like the WM_FILL protocol.
 *
 * Portable C99, stdint.h only: tests/test_gui.c checks the layout against
 * the panel's real client size.
 */
#ifndef GUI_PANEL_H
#define GUI_PANEL_H

#include <stdint.h>
#include "chrome.h"

#define PANEL_RULE_Y 134u     /* hairline between facts and Display */
#define PANEL_CAPTION_Y 140u  /* "Wallpaper" caption */
#define PANEL_SWATCH_Y 160u   /* top of the swatch row */
#define PANEL_SWATCH_W 44u
#define PANEL_SWATCH_H 30u
#define PANEL_SWATCH_GAP 8u
#define PANEL_SWATCH_X0 10u
#define PANEL_LABEL_Y 198u    /* name of the selected wallpaper */

/* Smallest client area that holds the whole Display section. gui_hw.c
 * static-asserts the My Computer window against this. */
#define PANEL_MIN_CLIENT_W \
    (PANEL_SWATCH_X0 + (uint32_t)LUNA_WALL_N * (PANEL_SWATCH_W + PANEL_SWATCH_GAP) - PANEL_SWATCH_GAP)
#define PANEL_MIN_CLIENT_H (PANEL_LABEL_Y + 16u)

static inline uint32_t panel_swatch_x(uint32_t i)
{
    return PANEL_SWATCH_X0 + i * (PANEL_SWATCH_W + PANEL_SWATCH_GAP);
}

/* Swatch index under a client-local point, or -1. The gap between tiles
 * and the label row below them are over no swatch. */
static inline int panel_swatch_hit(uint32_t lx, uint32_t ly)
{
    uint32_t i;
    if (ly < PANEL_SWATCH_Y || ly >= PANEL_SWATCH_Y + PANEL_SWATCH_H)
        return -1;
    for (i = 0; i < (uint32_t)LUNA_WALL_N; i++) /* bound: LUNA_WALL_N */
    {
        uint32_t x = panel_swatch_x(i);
        if (lx >= x && lx < x + PANEL_SWATCH_W)
            return (int)i;
    }
    return -1;
}

#endif /* GUI_PANEL_H */
