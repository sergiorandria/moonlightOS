/* userspace/gui/compositor.c - Window layout + occlusion math. No LFB touch:
 * the gui ELF (tid 10) is the only compositor that may paint.
 *
 * The previous version only counted allocated window slots. This one keeps
 * each window's rectangle and z-order, so wm_compose() can report how many
 * windows actually contribute visible pixels. A window is fully occluded
 * when the union of the higher windows' intersections covers its area;
 * that union is computed exactly by inclusion-exclusion (at most WM_N-1
 * occluders, so at most eight subsets). Pure C99, no allocation.
 */
#include "compositor.h"

typedef struct
{
    uint32_t x, y, w, h;
    uint64_t z; /* creation order: larger paints later (on top) */
    uint8_t used;
} wm_window_t;

static wm_window_t wm_win[WM_N];
static uint64_t wm_z_next;

typedef struct
{
    uint32_t x, y, w, h;
} wm_rect_t;

static int wm_rect_intersect(const wm_rect_t *a, const wm_rect_t *b, wm_rect_t *out)
{
    uint32_t x0, y0, x1, y1;
    if (!a || !b || !out)
        return 0;
    x0 = a->x > b->x ? a->x : b->x;
    y0 = a->y > b->y ? a->y : b->y;
    /* Ends cannot wrap: wm_place_ok kept x+w / y+h inside the frame. */
    x1 = (a->x + a->w) < (b->x + b->w) ? (a->x + a->w) : (b->x + b->w);
    y1 = (a->y + a->h) < (b->y + b->h) ? (a->y + a->h) : (b->y + b->h);
    if (x1 <= x0 || y1 <= y0)
        return 0;
    out->x = x0;
    out->y = y0;
    out->w = x1 - x0;
    out->h = y1 - y0;
    return 1;
}

static uint64_t wm_rect_area(const wm_rect_t *r)
{
    return (uint64_t)r->w * (uint64_t)r->h;
}

/* Area covered by the union of `n` rectangles. n <= WM_N-1 (3), so the
 * 2^n subset walk is tiny; each subset's rect is the intersection of its
 * members. Inclusion-exclusion: |A u B u C| = sum|Ai| - sum|Ai n Aj| +
 * |A n B n C|. */
static uint64_t wm_union_area(const wm_rect_t *r, int n)
{
    uint64_t area = 0;
    int subsets = 1 << n;
    for (int mask = 1; mask < subsets; mask++)
    {
        wm_rect_t acc = r[0];
        int first = 1;
        int bits = 0;
        for (int i = 0; i < n; i++)
        {
            if (!(mask & (1 << i)))
                continue;
            bits++;
            if (first)
            {
                acc = r[i];
                first = 0;
            }
            else if (!wm_rect_intersect(&acc, &r[i], &acc))
            {
                bits = 0; /* empty intersection contributes nothing */
                break;
            }
        }
        if (bits == 0)
            continue;
        if (bits & 1)
            area += wm_rect_area(&acc);
        else
            area -= wm_rect_area(&acc);
    }
    return area;
}

static int wm_visible(int idx)
{
    const wm_window_t *w = &wm_win[idx];
    wm_rect_t self, occ[WM_N];
    uint64_t covered;
    int n = 0;

    self.x = w->x;
    self.y = w->y;
    self.w = w->w;
    self.h = w->h;
    for (int j = 0; j < WM_N; j++)
    {
        wm_rect_t hit;
        if (j == idx || !wm_win[j].used || wm_win[j].z <= w->z)
            continue;
        if (wm_rect_intersect(&self, &(wm_rect_t){wm_win[j].x, wm_win[j].y,
                                                 wm_win[j].w, wm_win[j].h},
                              &hit))
            occ[n++] = hit;
    }
    if (n == 0)
        return 1;
    covered = wm_union_area(occ, n);
    return covered < wm_rect_area(&self);
}

int wm_create(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (!wm_id_ok(id) || wm_win[id].used)
        return -1;
    if (!wm_place_ok(x, y, w, h))
        return -1;
    wm_win[id].x = x;
    wm_win[id].y = y;
    wm_win[id].w = w;
    wm_win[id].h = h;
    wm_win[id].z = ++wm_z_next;
    wm_win[id].used = 1;
    return 0;
}

int wm_destroy(uint32_t id)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    wm_win[id].used = 0;
    wm_win[id].x = wm_win[id].y = wm_win[id].w = wm_win[id].h = 0;
    wm_win[id].z = 0;
    return 0;
}

int wm_raise(uint32_t id)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    wm_win[id].z = ++wm_z_next;
    return 0;
}

int wm_get(uint32_t id, wm_info_t *out)
{
    if (!out || !wm_id_ok(id) || !wm_win[id].used)
        return -1;
    out->id = id;
    out->x = wm_win[id].x;
    out->y = wm_win[id].y;
    out->w = wm_win[id].w;
    out->h = wm_win[id].h;
    return 0;
}

int wm_hit(uint32_t px, uint32_t py)
{
    int best = -1;
    uint64_t best_z = 0;
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        const wm_window_t *w = &wm_win[i];
        if (!w->used || w->z < best_z)
            continue;
        if (px < w->x || py < w->y)
            continue;
        if (px >= w->x + w->w || py >= w->y + w->h)
            continue;
        best = i;
        best_z = w->z;
    }
    return best;
}

/* Insertion sort by z (WM_N <= 4); bottom first so the caller paints in
 * order and the last write is the top window. */
int wm_order(wm_info_t *out, int cap)
{
    wm_info_t tmp[WM_N];
    int n = 0;
    if (!out || cap <= 0)
        return 0;
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        wm_info_t cur;
        int j;
        if (!wm_win[i].used)
            continue;
        cur.id = (uint32_t)i;
        cur.x = wm_win[i].x;
        cur.y = wm_win[i].y;
        cur.w = wm_win[i].w;
        cur.h = wm_win[i].h;
        for (j = n; j > 0; j--)
        { /* bound: WM_N - 1 */
            if (wm_win[tmp[j - 1].id].z <= wm_win[i].z)
                break;
            tmp[j] = tmp[j - 1];
        }
        tmp[j] = cur;
        n++;
    }
    if (n > cap)
        n = cap;
    for (int i = 0; i < n; i++) /* bound: WM_N */
        out[i] = tmp[i];
    return n;
}

/* Number of windows that still contribute visible pixels. */
int wm_compose(void)
{
    int n = 0;
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        if (wm_win[i].used && wm_visible(i))
            n++;
    }
    return n;
}

/* Legacy name kept for the next-layer API; same occlusion-aware result. */
int wm_compose_stub(void)
{
    return wm_compose();
}
