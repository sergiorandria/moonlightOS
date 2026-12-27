/*
 * comp_occlusion.h - rectangle intersection, union coverage and visibility.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_OCCLUSION_H
#define GUI_COMP_OCCLUSION_H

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

#endif /* GUI_COMP_OCCLUSION_H */
