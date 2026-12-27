/*
 * comp_lifecycle.h - window creation and id allocation.
 *
 * Verbatim split from compositor.c; included only by that translation
 * unit (and host tests that include compositor.c directly). Not
 * standalone: shares window state and geometry helpers defined in
 * earlier unity headers.
 */
#ifndef GUI_COMP_LIFECYCLE_H
#define GUI_COMP_LIFECYCLE_H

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

#endif /* GUI_COMP_LIFECYCLE_H */
