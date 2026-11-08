/* userspace/gui/wm.h - Window placement math (S4d). Pure C.
 *
 * A window rectangle is the OUTER frame, chrome included. The compositor
 * paints that rectangle opaquely, so occlusion is computed on it. The
 * client area is (x+1, y+CHROME_H, w-2, h-CHROME_H-1); surf.h stores it in
 * a SURF_MAX_W-stride surface (narrow windows use only their prefix).
 *
 * No LFB touch here: the gui ELF (tid 10) is the only compositor that may
 * paint; compositor.c owns z-order/hit-testing. */
#ifndef GUI_WM_H
#define GUI_WM_H

#include <stdint.h>
#include "chrome.h"
#include "rect.h"
#include "surf.h"

#define WM_N 4
#define WM_TITLE_H CHROME_H
#define WM_MIN_W (8u + 8u)                              /* border + one title cell (title clips) */
#define WM_MIN_H ((uint32_t)CHROME_H + 1u + 16u)        /* 16px client row */
#define WM_MAX_W (SURF_MAX_W + 2u)                      /* frame + border */
#define WM_MAX_H (SURF_MAX_H + CHROME_H + 1u)

_Static_assert(WM_N <= SURF_N, "window count must fit the surface arena");

static inline int wm_id_ok(uint32_t id)
{
    return id < (uint32_t)WM_N;
}

/* Outer rect: fits the screen, keeps a usable client area, and starts below
 * the server-only chrome band. */
static inline int wm_place_ok(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (w < WM_MIN_W || w > WM_MAX_W)
        return 0;
    if (h < WM_MIN_H || h > WM_MAX_H)
        return 0;
    if (y < (uint32_t)WM_TITLE_H)
        return 0; /* chrome is server-only */
    if (!rect_fill_ok(x, y, w, h))
        return 0;
    return 1;
}

static inline uint32_t wm_z_clamp(uint32_t z)
{
    if (z >= (uint32_t)WM_N)
        return (uint32_t)WM_N - 1u;
    return z;
}

static inline uint32_t wm_client_x(uint32_t x)
{
    return x + 1u;
}

static inline uint32_t wm_client_y(uint32_t y)
{
    return y + (uint32_t)CHROME_H;
}

static inline uint32_t wm_client_w(uint32_t w)
{
    return w - 2u;
}

static inline uint32_t wm_client_h(uint32_t h)
{
    return h - (uint32_t)CHROME_H - 1u;
}

#endif /* GUI_WM_H */
