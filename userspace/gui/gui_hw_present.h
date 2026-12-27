/*
 * gui_hw_present.h - modal routing, compose present and pointer state.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_PRESENT_H
#define GUI_HW_PRESENT_H

/* The topmost open modal, or NULL (selection logic: chrome_win.h). */
static const chrome_win_t *chrome_win_active(void)
{
    int i = chrome_win_pick(chrome_wins, CHROME_WIN_N, CHROME_WIN_ANY);
    return i >= 0 ? &chrome_wins[i] : 0;
}

static int chrome_win_modal_open(void)
{
    return chrome_win_active() != 0;
}

/* Press dispatch. over_taskbar_only != 0 asks the pick for an over-taskbar
 * entry (the pre-taskbar call); 0 asks for an under-taskbar one (the
 * post-taskbar call). 1 = consumed. */
static int chrome_win_press(uint32_t px, uint32_t py, int over_taskbar_only)
{
    int i = chrome_win_pick(chrome_wins, CHROME_WIN_N,
                            over_taskbar_only ? CHROME_WIN_OVER : CHROME_WIN_UNDER);
    return i >= 0 ? chrome_wins[i].press(px, py) : 0;
}

/* Key dispatch, topmost-first. 1 = consumed (the modal owns the key). */
static int chrome_win_key(uint16_t code, int pressed)
{
    int i = chrome_win_pick(chrome_wins, CHROME_WIN_N, CHROME_WIN_ANY);
    return i >= 0 ? chrome_wins[i].key(code, pressed) : 0;
}

static void gui_present(void)
{
    uint32_t ids[WM_N];
    wm_info_t win[WM_N];
    uint32_t i;
    int n = wm_order(ids, WM_N);
    int m = 0;
    /* The caption band shows FOCUS, not z-order: a window can be on top and
     * still not own the keyboard, and exactly one caption is navy at a
     * time. lfb_window() applies that rule to every window now, the
     * console included, so there is no separate desktop caption to paint. */
    int active = wm_focused();

    /* Paint list in z-order, bottom first. A record that will not read is a
     * window that is gone, and a window that is gone occupies no pixels. */
    for (int k = 0; k < n; k++) /* bound: WM_N */
    {
        if (wm_get(ids[k], &win[m]) == 0)
            m++;
    }

    lfb = frame_ptr(frame_back);
    lfb_blit_desktop(win, m, 0u, (uint32_t)FB_HEIGHT);
    for (int k = 0; k < m; k++) /* bound: WM_N */
        lfb_window(&win[k], (int)win[k].id == active);
    lfb_taskbar();
    if (start_open)
        lfb_start_panel(menu_hover);
    lfb_menu_popup();
    for (i = 0; i < CHROME_WIN_N; i++) /* bound: CHROME_WIN_N */
        if (chrome_wins[i].is_open())
            chrome_wins[i].paint();
    cursor_draw();

    /* Flip: the frame just composed becomes the visible 600-row half. */
    if (vbe_regs)
        vbe_regs[PCI_VBE_IDX_Y_OFFSET] = (uint16_t)(frame_back ? (uint32_t)FB_HEIGHT : 0u);
    frame_back ^= 1u;

    frame_dirty = 0;
    dirty_y0 = (uint32_t)FB_HEIGHT;
    dirty_y1 = 0;
}

/* Motion while the left button is held: follow the pointer with the grab
 * offset the press recorded, clamped by wm_drag_*() so the window can never
 * leave the desktop or cover the taskbar. */
static void gui_mouse_drag(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    uint32_t nx, ny;
    if (drag_slot < 0)
        return;
    if (wm_get((uint32_t)drag_slot, &wi) != 0)
    {
        drag_slot = -1;
        return;
    }
    nx = wm_drag_x((int32_t)px, drag_dx, wi.w);
    ny = wm_drag_y((int32_t)py, drag_dy, wi.h);
    if (nx == wi.x && ny == wi.y)
        return;
    cap_last_slot = -1; /* a moved window's next grab starts a fresh count */
    if (wm_move((uint32_t)drag_slot, nx, ny) == 0)
        frame_dirty = 1;
}

/* Motion while a frame border is held. The dragged edge follows the pointer
 * and the opposite edge stays put (wm_resize_drag), then the server
 * reallocates the client surface and tells the app. A rect that did not
 * change is not reallocated: pointer motion that only moves along the
 * grabbed edge must not churn the arena. */
static void gui_mouse_resize(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    uint32_t x, y, w, h;
    if (resize_slot < 0)
        return;
    if (wm_get((uint32_t)resize_slot, &wi) != 0)
    {
        resize_slot = -1;
        return;
    }
    x = wi.x;
    y = wi.y;
    w = wi.w;
    h = wi.h;
    wm_resize_drag(resize_edge, (int32_t)px, (int32_t)py, &x, &y, &w, &h);
    if (x == wi.x && y == wi.y && w == wi.w && h == wi.h)
        return;
    (void)gui_window_apply_rect((uint32_t)resize_slot, x, y, w, h);
}

/* Everything that must follow a pointer position change, whether the
 * device reported a delta (virtio-mouse) or an absolute axis
 * (virtio-tablet). One home for it is what makes both devices behave
 * identically: a drag follows the grab offset, and the Start menu's hover
 * row is recomputed from chrome_menu_hit(), the same test a click uses. */
static void gui_pointer_moved(void)
{
    if (mouse.left && resize_slot >= 0)
    {
        gui_mouse_resize((uint32_t)mouse.x, (uint32_t)mouse.y);
        return;
    }
    if (mouse.left && drag_slot >= 0)
    {
        gui_mouse_drag((uint32_t)mouse.x, (uint32_t)mouse.y);
        return;
    }
    /* A held left button over a client window belongs to that app: it gets
     * client-local motion (inside the rectangle only, so a drag that leaves
     * the window just stops updating, as on a real desktop). */
    if (mouse.left && client_grab >= 0)
    {
        wm_info_t cw;
        if (wm_get((uint32_t)client_grab, &cw) == 0 &&
            gui_is_client((uint32_t)client_grab) &&
            (uint32_t)mouse.x >= wm_client_x(cw.x) &&
            (uint32_t)mouse.y >= win_client_y(&cw) &&
            (uint32_t)mouse.x < wm_client_x(cw.x) + wm_client_w(cw.w) &&
            (uint32_t)mouse.y < win_client_y(&cw) + win_client_h(&cw))
        {
            uint32_t lx = (uint32_t)mouse.x - wm_client_x(cw.x);
            uint32_t ly = (uint32_t)mouse.y - win_client_y(&cw);
            gui_send_event((unsigned long)wm_owner((uint32_t)client_grab),
                           GUI_EV_MOUSE_MOVE, (uint32_t)client_grab,
                           (lx << 16) | ly, 1u);
            frame_dirty = 1;
            return;
        }
    }
    /* An open window menu tracks the pointer over its popup and titles. Its
     * own highlight is the only feedback, and no other region (window
     * drag, Start row) may react while it owns the input. */
    if (open_menu_win >= 0)
    {
        gui_menu_hover((uint32_t)mouse.x, (uint32_t)mouse.y);
        return;
    }
    /* Held-button drags on client windows (e.g. a Paint stroke) are the
     * app's own business: it receives the motion as events already. */
    if (start_open)
    {
        int h = chrome_menu_hit((uint32_t)mouse.x, (uint32_t)mouse.y);
        if (h != menu_hover)
        {
            menu_hover = h;
            frame_dirty = 1;
        }
    }
}

#endif /* GUI_HW_PRESENT_H */
