/*
 * comp_destroy.h - window destruction and owner sweeps.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_DESTROY_H
#define GUI_COMP_DESTROY_H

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

#endif /* GUI_COMP_DESTROY_H */
