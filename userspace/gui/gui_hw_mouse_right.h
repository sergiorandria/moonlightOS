/*
 * gui_hw_mouse_right.h - right mouse press forwarding to client windows.
 *
 * Verbatim split from gui_hw_mouse.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_MOUSE_RIGHT_H
#define GUI_HW_MOUSE_RIGHT_H

/* Right press: forwarded to client windows (the Minesweeper app flags
 * on button 2); server-owned windows ignore it - there is no context
 * menu on this desktop. */
static void gui_mouse_press_right(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    int slot;

    /* Modals and menus own the input: a right press only dismisses an open
     * menu, and cannot reach a window under a dialog. */
    if (chrome_win_modal_open())
        return;
    if (open_menu_win >= 0)
    {
        menu_popup_close();
        return;
    }
    slot = wm_hit(px, py);
    if (slot < 0 || wm_get((uint32_t)slot, &wi) != 0)
        return;
    if (gui_is_client((uint32_t)slot))
    {
        if (px < wm_client_x(wi.x) || py < win_client_y(&wi) ||
            px >= wm_client_x(wi.x) + wm_client_w(wi.w) ||
            py >= win_client_y(&wi) + win_client_h(&wi))
            return;
        wm_raise((uint32_t)slot);
        gui_send_event((unsigned long)wm_owner((uint32_t)slot), GUI_EV_MOUSE_DOWN,
                       (uint32_t)slot,
                       ((px - wm_client_x(wi.x)) << 16) |
                           (py - win_client_y(&wi)),
                       2u);
        frame_dirty = 1;
        return;
    }
}

#endif /* GUI_HW_MOUSE_RIGHT_H */
