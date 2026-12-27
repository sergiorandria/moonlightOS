/*
 * comp_maximize.h - maximize target, commit and state flag.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_MAXIMIZE_H
#define GUI_COMP_MAXIMIZE_H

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

#endif /* GUI_COMP_MAXIMIZE_H */
