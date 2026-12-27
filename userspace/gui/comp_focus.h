/*
 * comp_focus.h - owner lookup and keyboard focus selection.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_FOCUS_H
#define GUI_COMP_FOCUS_H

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

#endif /* GUI_COMP_FOCUS_H */
