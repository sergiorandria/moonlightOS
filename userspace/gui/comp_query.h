/*
 * comp_query.h - active topmost lookup, info getter and hit test.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_QUERY_H
#define GUI_COMP_QUERY_H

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

#endif /* GUI_COMP_QUERY_H */
