/* userspace/gui/surf.h - per-window client surfaces, allocated on demand.
 *
 * A window's client area lives in display RAM the kernel maps only into the
 * display server (kernel/kinternal.h GUI_WIN_VA and the two extra leaves).
 * The old design reserved one fixed 400x300 slot per window id, which capped
 * every window at 400x300 and made resize/maximize impossible. This header
 * now owns a tiny first-fit allocator over the same RAM: a window asks for
 * exactly the pixels it needs, gives them back when it closes, and can grow
 * to any size the arena can still hold (surf_pool_alloc returns 0 when it cannot).
 *
 * The arena is three VA segments, because the display RAM below the 32 MB
 * RAM limit is not one contiguous hole. Segment 0 is the original window
 * region; segments 1 and 2 use physical RAM the kernel never handed out
 * (above the frame pool and above the RTC page). Blocks record their VA,
 * so the allocator never assumes the segments are adjacent.
 *
 * Portable C99, stdint.h only. Nothing here dereferences the arena, so the
 * host tests can drive allocation, coalescing and indexing.
 */
#ifndef GUI_SURF_H
#define GUI_SURF_H

#include <stdint.h>

/* Window ids that own a surface: 0..9 (9 is the console, pool-backed like
 * every other window since the resize work). SURF_TMP_ID is one extra
 * allocatable slot the resize path uses to hold a window's pixels across a
 * free/alloc pair; it is never a window id. */
#define SURF_N 10
#define SURF_TMP_ID SURF_N
/* Upper bound a client may ask for. The window manager's outer-rect rules
 * are tighter (the frame and the taskbar come out of these); this only keeps
 * a corrupt record from overflowing the pixel arithmetic. */
#define SURF_MAX_W 800u
#define SURF_MAX_H 570u

/* The three mapped segments, in VA pixels. Kernel mapping:
 *   0x819E0000  segment 0, 0x420000 B   (l1_t[10][12..14], VA == PA)
 *   0x82000000  segment 1, 0x100000 B   (l1_t[10][16] -> PA 0x81700000)
 *   0x82200000  segment 2, 0x1FF000 B   (l1_t[10][17] -> PA 0x81E01000)
 * Segment 0 begins just past the 800x600 desktop surface. Segment 1 is the
 * 1 MB between the frame pool (ends 0x81700000) and that surface; segment 2
 * is the RAM above the read-only RTC page at 0x81E00000, ending at 32 MB.
 * All three are physical RAM the kernel only maps into the display server,
 * and blocks record their VA, so the allocator never assumes they touch. */
#define SURF_SEG0_VA 0x819E0000UL
#define SURF_SEG0_BYTES 0x420000UL
#define SURF_SEG1_VA 0x82000000UL
#define SURF_SEG1_BYTES 0x100000UL
#define SURF_SEG2_VA 0x82200000UL
#define SURF_SEG2_BYTES 0x1FF000UL
#define SURF_ARENA_BYTES (SURF_SEG0_BYTES + SURF_SEG1_BYTES + SURF_SEG2_BYTES)
#define SURF_ARENA_PX (SURF_ARENA_BYTES / 4u)

/* Blocks are sorted by VA and coalesce on free. In the worst interleaving,
 * each live block can sit between two free ones and each segment can have a
 * free block at either end, so 3*(SURF_N+1)+3 is a safe bound (the +1 is
 * the temp slot). The array costs a few hundred bytes of BSS, not arena
 * pixels. */
#define SURF_BLK_N (3u * (SURF_N + 1u) + 3u)
#define SURF_NO_BLK 0xFFu

typedef struct
{
    uint32_t va;   /* first pixel, absolute VA in BYTES */
    uint32_t size; /* PIXELS: w*h for a live block, capacity when free */
    uint32_t w, h; /* live client size */
    uint8_t used;
    uint8_t sid; /* owning window id, SURF_NO_BLK when free */
} surf_blk_t;

typedef struct
{
    surf_blk_t blk[SURF_BLK_N];
    uint8_t n; /* blocks, sorted by va, covering every segment exactly */
} surf_pool_t;

static inline int surf_id_ok(uint32_t sid)
{
    return sid < (uint32_t)SURF_N;
}

/* Allocatable ids for the pool itself: window ids plus the temp slot. */
static inline int surf_alloc_id_ok(uint32_t sid)
{
    return sid <= (uint32_t)SURF_TMP_ID;
}

static inline int surf_wh_ok(uint32_t wh)
{
    uint32_t w = (wh >> 16) & 0xFFFFu;
    uint32_t h = wh & 0xFFFFu;
    if (w == 0u || h == 0u)
        return 0;
    return w <= (uint32_t)SURF_MAX_W && h <= (uint32_t)SURF_MAX_H;
}

/* Append one free block. Segments are added low to high in pool_init. */
static inline int surf_add_segment(surf_pool_t *p, uint32_t va, uint32_t bytes)
{
    uint32_t px;
    if (!p || bytes == 0u || (bytes & 3u) != 0u || p->n >= (uint8_t)SURF_BLK_N)
        return 0;
    px = bytes / 4u;
    p->blk[p->n].va = va;
    p->blk[p->n].size = px;
    p->blk[p->n].w = 0u;
    p->blk[p->n].h = 0u;
    p->blk[p->n].used = 0u;
    p->blk[p->n].sid = (uint8_t)SURF_NO_BLK;
    p->n = (uint8_t)(p->n + 1u);
    return 1;
}

static inline void surf_pool_init(surf_pool_t *p)
{
    uint32_t i;
    if (!p)
        return;
    p->n = 0u;
    for (i = 0; i < (uint32_t)SURF_BLK_N; i++) /* bound: SURF_BLK_N */
        p->blk[i].used = 0u, p->blk[i].sid = (uint8_t)SURF_NO_BLK;
    (void)surf_add_segment(p, (uint32_t)SURF_SEG0_VA, (uint32_t)SURF_SEG0_BYTES);
    (void)surf_add_segment(p, (uint32_t)SURF_SEG1_VA, (uint32_t)SURF_SEG1_BYTES);
    (void)surf_add_segment(p, (uint32_t)SURF_SEG2_VA, (uint32_t)SURF_SEG2_BYTES);
}

/* Live block for a window id, or -1. */
static inline int surf_pool_blk_of(const surf_pool_t *p, uint32_t sid)
{
    uint32_t i;
    if (!p || !surf_alloc_id_ok(sid))
        return -1;
    for (i = 0; i < (uint32_t)p->n; i++) /* bound: SURF_BLK_N */
        if (p->blk[i].used && p->blk[i].sid == (uint8_t)sid)
            return (int)i;
    return -1;
}

static inline int surf_pool_live(const surf_pool_t *p, uint32_t sid)
{
    return surf_pool_blk_of(p, sid) >= 0;
}

static inline uint32_t surf_pool_va(const surf_pool_t *p, uint32_t sid)
{
    int i = surf_pool_blk_of(p, sid);
    return i >= 0 ? p->blk[i].va : 0u;
}

static inline uint32_t surf_pool_stride(const surf_pool_t *p, uint32_t sid)
{
    int i = surf_pool_blk_of(p, sid);
    return i >= 0 ? p->blk[i].w : 0u;
}

static inline uint32_t surf_pool_w(const surf_pool_t *p, uint32_t sid)
{
    return surf_pool_stride(p, sid);
}

static inline uint32_t surf_pool_h(const surf_pool_t *p, uint32_t sid)
{
    int i = surf_pool_blk_of(p, sid);
    return i >= 0 ? p->blk[i].h : 0u;
}

/* Can a w x h record be allocated without changing the pool? First fit,
 * exactly as surf_pool_alloc executes it, so a maximize can be refused before any
 * state is touched. */
static inline int surf_pool_fit(const surf_pool_t *p, uint32_t w, uint32_t h)
{
    uint32_t need, i;
    if (!p || w == 0u || h == 0u)
        return 0;
    if (w > (uint32_t)SURF_MAX_W || h > (uint32_t)SURF_MAX_H)
        return 0;
    if (w > (uint32_t)SURF_ARENA_PX / h)
        return 0;
    need = w * h;
    for (i = 0; i < (uint32_t)p->n; i++) /* bound: SURF_BLK_N */
        if (!p->blk[i].used && p->blk[i].size >= need)
            return 1;
    return 0;
}

/* Allocate a w x h client for sid. 0 on success, -1 when the id is busy,
 * the size is illegal, or no free run is large enough. */
static inline int surf_pool_alloc(surf_pool_t *p, uint32_t sid, uint32_t w, uint32_t h)
{
    uint32_t need, i;
    if (!p || !surf_alloc_id_ok(sid) || w == 0u || h == 0u)
        return -1;
    if (surf_pool_blk_of(p, sid) >= 0)
        return -1;
    if (w > (uint32_t)SURF_MAX_W || h > (uint32_t)SURF_MAX_H)
        return -1;
    if (w > (uint32_t)SURF_ARENA_PX / h)
        return -1;
    need = w * h;
    for (i = 0; i < (uint32_t)p->n; i++) /* bound: SURF_BLK_N */
    {
        surf_blk_t *b = &p->blk[i];
        if (b->used || b->size < need)
            continue;
        if (b->size == need)
        {
            b->used = 1u;
            b->sid = (uint8_t)sid;
            b->w = w;
            b->h = h;
            return 0;
        }
        /* Split: take the front, leave the rest free. */
        if (p->n >= (uint8_t)SURF_BLK_N)
            return -1; /* unreachable with SURF_N live blocks */
        {
            uint32_t j;
            for (j = p->n; j > i + 1u; j--) /* bound: SURF_BLK_N */
                p->blk[j] = p->blk[j - 1u];
            p->blk[i + 1u].va = b->va + need * 4u; /* va is bytes, need is pixels */
            p->blk[i + 1u].size = b->size - need;
            p->blk[i + 1u].w = 0u;
            p->blk[i + 1u].h = 0u;
            p->blk[i + 1u].used = 0u;
            p->blk[i + 1u].sid = (uint8_t)SURF_NO_BLK;
            p->n = (uint8_t)(p->n + 1u);
        }
        b->size = need;
        b->used = 1u;
        b->sid = (uint8_t)sid;
        b->w = w;
        b->h = h;
        return 0;
    }
    return -1;
}

/* Give a window's pixels back and coalesce with equal neighbours. */
static inline void surf_pool_free(surf_pool_t *p, uint32_t sid)
{
    int i = surf_pool_blk_of(p, sid);
    if (i < 0)
        return;
    p->blk[i].used = 0u;
    p->blk[i].sid = (uint8_t)SURF_NO_BLK;
    p->blk[i].w = 0u;
    p->blk[i].h = 0u;
    if ((uint32_t)(i + 1) < (uint32_t)p->n && !p->blk[i + 1].used &&
        p->blk[i].va + p->blk[i].size * 4u == p->blk[i + 1].va) /* va bytes, size px */
    {
        uint32_t j;
        p->blk[i].size += p->blk[i + 1].size;
        for (j = (uint32_t)i + 1u; j + 1u < (uint32_t)p->n; j++) /* bound: SURF_BLK_N */
            p->blk[j] = p->blk[j + 1u];
        p->n = (uint8_t)(p->n - 1u);
    }
    if (i > 0 && !p->blk[i - 1].used &&
        p->blk[i - 1].va + p->blk[i - 1].size * 4u == p->blk[i].va)
    {
        uint32_t j;
        p->blk[i - 1].size += p->blk[i].size;
        for (j = (uint32_t)i; j + 1u < (uint32_t)p->n; j++) /* bound: SURF_BLK_N */
            p->blk[j] = p->blk[j + 1u];
        p->n = (uint8_t)(p->n - 1u);
    }
}

/* Pixels currently handed out (the pool's live footprint, not the arena). */
static inline uint32_t surf_pool_used_px(const surf_pool_t *p)
{
    uint32_t i, n = 0u;
    if (!p)
        return 0u;
    for (i = 0; i < (uint32_t)p->n; i++) /* bound: SURF_BLK_N */
        if (p->blk[i].used)
            n += p->blk[i].size;
    return n;
}

/* VA of a pixel inside surface sid. */
static inline uint32_t surf_pool_px(const surf_pool_t *p, uint32_t sid, uint32_t x, uint32_t y)
{
    int i = surf_pool_blk_of(p, sid);
    if (i < 0)
        return 0u;
    return p->blk[i].va + (y * p->blk[i].w + x) * 4u;
}

/* Client-local rectangle [x,x+w) x [y,y+h) fits the cw x ch client area and
 * that area is the live surface. */
static inline int surf_pool_fill_ok(const surf_pool_t *p, uint32_t sid, uint32_t cw, uint32_t ch,
                               uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    uint32_t xe, ye;
    int i = surf_pool_blk_of(p, sid);
    if (i < 0 || cw == 0u || ch == 0u || w == 0u || h == 0u)
        return 0;
    if (cw > p->blk[i].w || ch > p->blk[i].h)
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
