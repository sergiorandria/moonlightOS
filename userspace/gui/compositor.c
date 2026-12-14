/* userspace/gui/compositor.c - Window layout + occlusion math. No LFB touch:
 * the gui ELF (tid 10) is the only compositor that may paint.
 *
 * Each window keeps its rectangle, z-order, title and minimized flag, so
 * wm_compose() can report how many windows actually contribute visible
 * pixels. A window is fully occluded when the union of the higher windows'
 * intersections covers its area; that union is computed exactly by
 * inclusion-exclusion (at most WM_N-1 occluders, so at most eight subsets).
 * Pure C99, no allocation.
 */
#include "compositor.h"

typedef struct
{
    uint32_t x, y, w, h;
    uint64_t z; /* creation order: larger paints later (on top) */
    char title[WM_TITLE_MAX];
    uint8_t used;
    uint8_t minimized;
    uint8_t owner; /* creating tid, or WM_OWNER_SERVER */
    uint8_t menubar;
    uint8_t maximized;
    uint32_t save_x, save_y, save_w, save_h; /* garden-variety rect before maximizing */
} wm_window_t;

static wm_window_t wm_win[WM_N];
static uint64_t wm_z_next;
/* Keyboard focus. Deliberately separate from z-order: the topmost window is
 * not necessarily the one the keyboard is talking to (a terminal on top of an
 * unfocused browser is exactly that case), and the caption band shows FOCUS,
 * which is why this is the only state present() reads for "active". -1 means
 * the desktop/console owns the keyboard. */
static int wm_focus_id = -1;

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

/* A window contributes pixels when it is not minimized and some of its
 * area is above every higher window. */
static int wm_visible(int idx)
{
    const wm_window_t *w = &wm_win[idx];
    wm_rect_t self, occ[WM_N];
    uint64_t covered;
    int n = 0;

    if (w->minimized)
        return 0;
    self.x = w->x;
    self.y = w->y;
    self.w = w->w;
    self.h = w->h;
    for (int j = 0; j < WM_N; j++)
    {
        wm_rect_t hit;
        if (j == idx || !wm_win[j].used || wm_win[j].minimized || wm_win[j].z <= w->z)
            continue;
        if (wm_rect_intersect(&self, &(wm_rect_t){wm_win[j].x, wm_win[j].y, wm_win[j].w, wm_win[j].h}, &hit))
            occ[n++] = hit;
    }
    if (n == 0)
        return 1;
    covered = wm_union_area(occ, n);
    return covered < wm_rect_area(&self);
}

/* "Window N" without a formatter: the default title before the owner
 * names its window. */
static void wm_title_default(wm_window_t *w, uint32_t id)
{
    static const char prefix[7] = {'W', 'i', 'n', 'd', 'o', 'w', ' '};
    uint32_t i;
    for (i = 0; i < 7u; i++) /* bound: 7 */
        w->title[i] = prefix[i];
    w->title[7] = (char)('0' + (int)(id % 10u));
    w->title[8] = '\0';
}

int wm_create(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    return wm_create_owned(id, x, y, w, h, WM_OWNER_SERVER);
}

int wm_create_owned(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint8_t owner)
{
    if (!wm_id_ok(id) || wm_win[id].used)
        return -1;
    if (!wm_place_ok_for(id, x, y, w, h))
        return -1;
    wm_win[id].x = x;
    wm_win[id].y = y;
    wm_win[id].w = w;
    wm_win[id].h = h;
    wm_win[id].z = ++wm_z_next;
    wm_win[id].used = 1;
    wm_win[id].minimized = 0;
    wm_win[id].owner = owner;
    wm_win[id].menubar = 0;
    wm_win[id].maximized = 0;
    wm_win[id].save_x = wm_win[id].save_y = wm_win[id].save_w = wm_win[id].save_h = 0u;
    wm_title_default(&wm_win[id], id);
    wm_focus_id = (int)id; /* a new window takes the keyboard, as 98 does */
    return 0;
}

int wm_alloc_id(void)
{
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        /* The console has no surface slot (its client lives in the desktop
         * surface and only the server paints it), so it is never handed to
         * an app even when it happens to be closed. */
        if ((uint32_t)i == (uint32_t)WM_CONSOLE_ID)
            continue;
        if (!wm_win[i].used)
            return i;
    }
    return -1;
}

int wm_owner(uint32_t id)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return (int)WM_OWNER_NONE;
    return (int)wm_win[id].owner;
}

int wm_set_focus(int id)
{
    if (id < 0)
    {
        wm_focus_id = -1;
        return 0;
    }
    if (!wm_id_ok((uint32_t)id) || !wm_win[id].used)
        return -1;
    wm_win[id].minimized = 0;
    wm_focus_id = id;
    return 0;
}

int wm_focused(void)
{
    if (wm_focus_id < 0)
        return -1;
    if (!wm_win[wm_focus_id].used || wm_win[wm_focus_id].minimized)
        return -1;
    return wm_focus_id;
}

/* Focus moves to the next topmost window (the caller's window is going
 * away, so it cannot keep the keyboard) and to -1 when none is left. */
static void wm_focus_successor(uint32_t gone)
{
    int best = -1;
    uint64_t best_z = 0;
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        const wm_window_t *w = &wm_win[i];
        if ((uint32_t)i == gone || !w->used || w->minimized)
            continue;
        if (best < 0 || w->z > best_z)
        {
            best = i;
            best_z = w->z;
        }
    }
    wm_focus_id = best;
}

int wm_destroy(uint32_t id)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    if (wm_focus_id == (int)id)
        wm_focus_successor(id);
    wm_win[id].used = 0;
    wm_win[id].minimized = 0;
    wm_win[id].owner = WM_OWNER_NONE;
    wm_win[id].menubar = 0;
    wm_win[id].x = wm_win[id].y = wm_win[id].w = wm_win[id].h = 0;
    wm_win[id].z = 0;
    wm_win[id].title[0] = '\0';
    return 0;
}

int wm_destroy_owned_except(uint8_t owner, uint32_t keep)
{
    int n = 0;
    for (uint32_t id = 0; id < (uint32_t)WM_N; id++)
    { /* bound: WM_N */
        if (id == keep)
            continue;
        if (wm_win[id].used && wm_win[id].owner == owner)
        {
            if (wm_destroy(id) == 0)
                n++;
        }
    }
    return n;
}

int wm_destroy_owned(uint8_t owner)
{
    return wm_destroy_owned_except(owner, (uint32_t)WM_N);
}

int wm_raise(uint32_t id)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    wm_win[id].z = ++wm_z_next;
    wm_win[id].minimized = 0;
    return 0;
}

int wm_move(uint32_t id, uint32_t x, uint32_t y)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    if (!wm_place_ok_for(id, x, y, wm_win[id].w, wm_win[id].h))
        return -1;
    wm_win[id].x = x;
    wm_win[id].y = y;
    return 0;
}

int wm_resize(uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    if (!wm_place_ok_for(id, x, y, w, h))
        return -1;
    wm_win[id].x = x;
    wm_win[id].y = y;
    wm_win[id].w = w;
    wm_win[id].h = h;
    return 0;
}

int wm_set_menubar(uint32_t id, int on)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    wm_win[id].menubar = on ? 1u : 0u;
    return 0;
}

int wm_set_title(uint32_t id, uint32_t off, uint32_t chars)
{
    uint32_t i;
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    if (off >= (uint32_t)WM_TITLE_MAX - 1u)
        return -1;
    for (i = 0; i < 4u && off + i < (uint32_t)WM_TITLE_MAX - 1u; i++) /* bound: 4 */
    {
        char c = (char)((chars >> (8u * i)) & 0xFFu);
        wm_win[id].title[off + i] = c;
        if (c == '\0')
            break;
    }
    /* Terminate after the last byte written: a short final chunk must not
     * leave the previous title's tail in place ("File" + "s" wrote
     * "Files 0" before this). */
    if (off + i < (uint32_t)WM_TITLE_MAX)
        wm_win[id].title[off + i] = '\0';
    return 0;
}

int wm_minimize(uint32_t id)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    if (wm_focus_id == (int)id)
        wm_focus_successor(id);
    wm_win[id].minimized = 1;
    return 0;
}

int wm_restore(uint32_t id)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    wm_win[id].minimized = 0;
    wm_win[id].z = ++wm_z_next;
    return 0;
}

int wm_minimized(uint32_t id)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return 0;
    return wm_win[id].minimized ? 1 : 0;
}

int wm_maximize_target(uint32_t id, uint32_t *x, uint32_t *y, uint32_t *w, uint32_t *h)
{
    if (!x || !y || !w || !h || !wm_id_ok(id) || !wm_win[id].used)
        return -1;
    if (wm_win[id].maximized)
    {
        *x = wm_win[id].save_x;
        *y = wm_win[id].save_y;
        *w = wm_win[id].save_w;
        *h = wm_win[id].save_h;
    }
    else
    {
        *x = 0u;
        *y = 0u;
        *w = (uint32_t)GUI_W;
        *h = (uint32_t)CHROME_WORK_H;
    }
    return 0;
}

int wm_commit_maximize(uint32_t id, const wm_info_t *before)
{
    if (!before || !wm_id_ok(id) || !wm_win[id].used)
        return -1;
    if (before->maximized)
    {
        wm_win[id].maximized = 0u;
    }
    else
    {
        wm_win[id].save_x = before->x;
        wm_win[id].save_y = before->y;
        wm_win[id].save_w = before->w;
        wm_win[id].save_h = before->h;
        wm_win[id].maximized = 1u;
    }
    return 0;
}

int wm_set_maximized(uint32_t id, int on)
{
    if (!wm_id_ok(id) || !wm_win[id].used)
        return -1;
    wm_win[id].maximized = on ? 1u : 0u;
    return 0;
}

int wm_active(void)
{
    int best = -1;
    uint64_t best_z = 0;
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        const wm_window_t *w = &wm_win[i];
        if (!w->used || w->minimized)
            continue;
        if (best < 0 || w->z > best_z)
        {
            best = i;
            best_z = w->z;
        }
    }
    return best;
}

int wm_get(uint32_t id, wm_info_t *out)
{
    uint32_t i;
    if (!out || !wm_id_ok(id) || !wm_win[id].used)
        return -1;
    out->id = id;
    out->x = wm_win[id].x;
    out->y = wm_win[id].y;
    out->w = wm_win[id].w;
    out->h = wm_win[id].h;
    out->menubar = wm_win[id].menubar;
    out->maximized = wm_win[id].maximized;
    for (i = 0; i < (uint32_t)WM_TITLE_MAX; i++) /* bound: WM_TITLE_MAX */
        out->title[i] = wm_win[id].title[i];
    return 0;
}

int wm_hit(uint32_t px, uint32_t py)
{
    int best = -1;
    uint64_t best_z = 0;
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        const wm_window_t *w = &wm_win[i];
        if (!w->used || w->minimized || w->z < best_z)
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

/* Insertion sort by z (WM_N <= 4) over ids; bottom first so the caller
 * paints in order and the last write is the top window. Minimized windows
 * are absent from the paint list. Ids only: a wm_info_t copy would make
 * the compiler emit a memcpy into the freestanding link. */
int wm_order(uint32_t *out, int cap)
{
    uint32_t tmp[WM_N];
    int n = 0;
    if (!out || cap <= 0)
        return 0;
    for (int i = 0; i < WM_N; i++)
    { /* bound: WM_N */
        int j;
        if (!wm_win[i].used || wm_win[i].minimized)
            continue;
        for (j = n; j > 0; j--)
        { /* bound: WM_N - 1 */
            if (wm_win[tmp[j - 1]].z <= wm_win[i].z)
                break;
            tmp[j] = tmp[j - 1];
        }
        tmp[j] = (uint32_t)i;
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
