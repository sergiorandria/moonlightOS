/*
 * comp_mutate.h - raise, move, resize, menubar and title updates.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_MUTATE_H
#define GUI_COMP_MUTATE_H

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

#endif /* GUI_COMP_MUTATE_H */
