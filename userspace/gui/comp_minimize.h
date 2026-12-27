/*
 * comp_minimize.h - minimize, restore and minimized query.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_MINIMIZE_H
#define GUI_COMP_MINIMIZE_H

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

#endif /* GUI_COMP_MINIMIZE_H */
