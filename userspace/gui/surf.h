/* userspace/gui/surf.h - Per-window client surfaces (S4d).
 *
 * A window's client area lives in the compositor arena the kernel maps
 * only into the display server (kernel/kinternal.h GUI_WIN_VA). Stride is
 * fixed at SURF_MAX_W so a surface is a plain 2-D array; the server clips
 * every write to the window's real client width/height, so the unused
 * columns of a narrow window are never read.
 *
 * Portable C99, stdint.h only. Nothing here dereferences the arena, so the
 * host tests can check the index math. No malloc, no host calls. */
#ifndef GUI_SURF_H
#define GUI_SURF_H
#include <stdint.h>

#define SURF_N 4
#define SURF_MAX_W 400
#define SURF_MAX_H 300
#define SURF_STRIDE SURF_MAX_W
#define SURF_BYTES (SURF_MAX_W * SURF_MAX_H * 4u)
/* Mirror of kernel/kinternal.h GUI_WIN_VA; the QEMU compositor markers fail
 * closed if the two ever disagree (a write would fault the display server). */
#define SURF_ARENA_VA 0x819E0000UL

static inline int surf_id_ok(uint32_t sid)
{
    return sid < (uint32_t)SURF_N;
}

/* wh = w<<16 | h; the surface bound, not the on-screen window bound. */
static inline int surf_wh_ok(uint32_t wh)
{
    uint32_t w = (wh >> 16) & 0xFFFFu;
    uint32_t h = wh & 0xFFFFu;
    if (w == 0u || h == 0u)
        return 0;
    return w <= (uint32_t)SURF_MAX_W && h <= (uint32_t)SURF_MAX_H;
}

/* Pixel index within surface sid (NOT an arena byte offset). */
static inline uint32_t surf_px(uint32_t sid, uint32_t x, uint32_t y)
{
    return sid * (SURF_BYTES / 4u) + y * (uint32_t)SURF_STRIDE + x;
}

/* Client-local rectangle [x,x+w) x [y,y+h) fits the cw x ch client area. */
static inline int surf_fill_ok(uint32_t sid, uint32_t cw, uint32_t ch,
                               uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t xe, ye;
    if (!surf_id_ok(sid))
        return 0;
    if (cw == 0u || ch == 0u)
        return 0;
    if (cw > (uint32_t)SURF_MAX_W || ch > (uint32_t)SURF_MAX_H)
        return 0;
    if (w == 0u || h == 0u)
        return 0;
    if (x >= cw || y >= ch)
        return 0;
    xe = x + w;
    if (xe < x || xe > cw)
        return 0;
    ye = y + h;
    if (ye < y || ye > ch)
        return 0;
    return 1;
}

#endif /* GUI_SURF_H */
