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

#define SURF_N 9
#define SURF_MAX_W 400
#define SURF_MAX_H 300
#define SURF_STRIDE SURF_MAX_W
#define SURF_BYTES (SURF_MAX_W * SURF_MAX_H * 4u)

/* Slot 4 is the small window (Minesweeper). The arena is 6 MB: one 800x600
 * terminal surface plus the window surfaces. Slots 0..3 are 400x300, slot 4
 * is a 240x200 surface, and slots 5..8 (Paint, Solitaire, Character Map,
 * Browser) are 400x300 again - so only that one slot has its own stride,
 * which is why the stride and the caps are functions of the id rather than
 * one global constant. */
#define SURF_SMALL_ID 4
#define SURF_SMALL_W 240
#define SURF_SMALL_H 200
/* Slots 0..3 and 5..8: SURF_MAX_W x SURF_MAX_H; slot 4: SURF_SMALL_*. */
#define SURF_SLOTS_FULL 8u

/* Arena footprint of the window surfaces, from SURF_ARENA_VA up. */
#define SURF_ARENA_BYTES (SURF_SLOTS_FULL * SURF_BYTES + SURF_SMALL_W * SURF_SMALL_H * 4u)
#define SURF_ARENA_CAP 0x420000u /* 0x819E0000..0x81E00000 in kernel/kinternal.h */

_Static_assert(SURF_ARENA_BYTES <= SURF_ARENA_CAP,
               "window surfaces must fit the compositor arena");
/* Mirror of kernel/kinternal.h GUI_WIN_VA; the QEMU compositor markers fail
 * closed if the two ever disagree (a write would fault the display server). */
#define SURF_ARENA_VA 0x819E0000UL

static inline int surf_id_ok(uint32_t sid)
{
    return sid < (uint32_t)SURF_N;
}

/* Largest client a slot can hold. */
static inline uint32_t surf_max_w(uint32_t sid)
{
    return sid == (uint32_t)SURF_SMALL_ID ? (uint32_t)SURF_SMALL_W : (uint32_t)SURF_MAX_W;
}

static inline uint32_t surf_max_h(uint32_t sid)
{
    return sid == (uint32_t)SURF_SMALL_ID ? (uint32_t)SURF_SMALL_H : (uint32_t)SURF_MAX_H;
}

/* Row stride of the slot, in pixels. */
static inline uint32_t surf_stride(uint32_t sid)
{
    return surf_max_w(sid);
}

/* First pixel of the slot inside the arena. Slots share one 4-byte pixel
 * array, so the offsets are pixel counts: four full surfaces, then the
 * small one, then the remaining full ones. */
static inline uint32_t surf_base_px(uint32_t sid)
{
    const uint32_t full = SURF_BYTES / 4u;               /* 120000 px */
    const uint32_t small = (SURF_SMALL_W * SURF_SMALL_H); /* 48000 px */
    if (sid == (uint32_t)SURF_SMALL_ID)
        return 4u * full;
    if (sid > (uint32_t)SURF_SMALL_ID)
        return 4u * full + small + (sid - 5u) * full;
    return sid * full;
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

/* Does a client of w x h fit the slot at all (a window is capped by its
 * own surface, so a 400x300 create cannot land in the small slot)? */
static inline int surf_window_ok(uint32_t sid, uint32_t w, uint32_t h)
{
    if (!surf_id_ok(sid) || w == 0u || h == 0u)
        return 0;
    return w <= surf_max_w(sid) && h <= surf_max_h(sid);
}

/* Pixel index within surface sid (NOT an arena byte offset). */
static inline uint32_t surf_px(uint32_t sid, uint32_t x, uint32_t y)
{
    return surf_base_px(sid) + y * surf_stride(sid) + x;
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
    if (!surf_window_ok(sid, cw, ch))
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
