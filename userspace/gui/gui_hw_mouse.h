/*
 * gui_hw_mouse.h - Start-menu activation, menu popups and mouse routing.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_MOUSE_H
#define GUI_HW_MOUSE_H

/* One left press, routed by region: taskbar chrome first, then the start
 * panel (modal for one click), then the window under the pointer — its
 * control buttons if the press is in the title bar, otherwise raise and
 * begin a title-bar drag. */
/* Run one Start-menu row. Both the mouse and the keyboard (Ctrl+Esc, arrows,
 * Enter) end up here, so a row behaves the same however it was chosen. */
static void start_menu_activate(int item)
{
    switch (chrome_menu_action((uint32_t)item))
    {
    case CHROME_MENU_ACT_COMPUTER:
        desktop_open_explorer();
        break;
    case CHROME_MENU_ACT_BROWSER:
        desktop_open_browser();
        break;
    case CHROME_MENU_ACT_EDITOR:
        desktop_open_editor();
        break;
    case CHROME_MENU_ACT_CALC:
        desktop_open_calc();
        break;
    case CHROME_MENU_ACT_MINES:
        desktop_open_mines();
        break;
    case CHROME_MENU_ACT_PAINT:
        desktop_open_paint();
        break;
    case CHROME_MENU_ACT_SOL:
        desktop_open_solitaire();
        break;
    case CHROME_MENU_ACT_CHARMAP:
        desktop_open_charmap();
        break;
    case CHROME_MENU_ACT_TRASH:
        desktop_open_trash();
        break;
    case CHROME_MENU_ACT_RUN:
        run_open = 1;
        run_len = 0;
        run_text[0] = '\0';
        break;
    case CHROME_MENU_ACT_RESTART:
        desktop_power_request("reboot");
        break;
    case CHROME_MENU_ACT_OFF:
        desktop_power_request("poweroff");
        break;
    default:
        break;
    }
    frame_dirty = 1;
}

/* ---- window menu input -------------------------------------------------- */

static void menu_popup_close(void)
{
    if (open_menu_win < 0 && open_menu_bar < 0 && open_menu_item < 0)
        return;
    open_menu_win = -1;
    open_menu_bar = -1;
    open_menu_item = -1;
    frame_dirty = 1;
}

/* Open (or switch to) a bar and highlight its first usable row, the way
 * 98 leaves the keyboard on the first command when a title is clicked. */
static void menu_popup_open(int win, int bar)
{
    if (win < 0 || win >= (int)WM_N || bar < 0 || bar >= (int)MENU_BARS)
        return;
    if ((uint32_t)bar >= (uint32_t)menus[win].nbars)
        return;
    open_menu_win = win;
    open_menu_bar = bar;
    open_menu_item = menu_item_first(&menus[win], (uint32_t)bar);
    frame_dirty = 1;
}

/* Send the highlighted command and close. The app sees only the id, exactly
 * like a WM_COMMAND from a 98 menu. */
static void menu_popup_activate(void)
{
    int win = open_menu_win, bar = open_menu_bar, item = open_menu_item;
    uint16_t cmd;

    if (win < 0 || bar < 0 || item < 0)
    {
        menu_popup_close();
        return;
    }
    if (!menu_item_selectable(&menus[win], (uint32_t)bar, (uint32_t)item))
    {
        menu_popup_close();
        return;
    }
    cmd = menus[win].bar[bar].item[item].cmd;
    menu_popup_close();
    if (cmd != 0u)
    {
        wm_info_t wi;
        if (wm_get((uint32_t)win, &wi) == 0)
            gui_send_event((unsigned long)wm_owner((uint32_t)win), GUI_EV_COMMAND,
                           (uint32_t)win, (uint32_t)cmd, 0u);
    }
    frame_dirty = 1;
}

/* 1 when the press belonged to an open menu. A click on another title
 * switches bars, a click on a row chooses it, and a click anywhere else
 * dismisses the menu and is swallowed - the press that closes a menu must
 * not also hit the window it was over. */
static int gui_menu_click(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    menu_box_t b;
    int item, bar;

    if (open_menu_win < 0)
        return 0;
    if (wm_get((uint32_t)open_menu_win, &wi) != 0)
    {
        menu_popup_close();
        return 1;
    }
    b = menu_popup_box(&menus[open_menu_win], (uint32_t)open_menu_bar, wi.x, wi.y);
    item = menu_popup_hit(&menus[open_menu_win], (uint32_t)open_menu_bar, &b, px, py);
    if (item >= 0)
    {
        open_menu_item = item;
        menu_popup_activate();
        return 1;
    }
    bar = menu_bar_hit(&menus[open_menu_win], wi.x, wi.y, px, py);
    if (bar >= 0)
    {
        if (bar == open_menu_bar)
            menu_popup_close();
        else
            menu_popup_open(open_menu_win, bar);
        return 1;
    }
    menu_popup_close();
    return 1;
}

/* Track the highlighted row while a popup is open. Moving across the title
 * row switches bars (98's click-and-slide behaviour); moving onto a
 * separator or a disabled row leaves nothing highlighted. */
static void gui_menu_hover(uint32_t px, uint32_t py)
{
    wm_info_t wi;
    menu_box_t b;
    int item, bar;

    if (open_menu_win < 0)
        return;
    if (wm_get((uint32_t)open_menu_win, &wi) != 0)
    {
        menu_popup_close();
        return;
    }
    bar = menu_bar_hit(&menus[open_menu_win], wi.x, wi.y, px, py);
    if (bar >= 0)
    {
        if (bar != open_menu_bar)
            menu_popup_open(open_menu_win, bar);
        return;
    }
    b = menu_popup_box(&menus[open_menu_win], (uint32_t)open_menu_bar, wi.x, wi.y);
    item = menu_popup_hit(&menus[open_menu_win], (uint32_t)open_menu_bar, &b, px, py);
    if (item >= 0 && !menu_item_selectable(&menus[open_menu_win], (uint32_t)open_menu_bar,
                                           (uint32_t)item))
        item = -1;
    if (item != open_menu_item)
    {
        open_menu_item = item;
        frame_dirty = 1;
    }
}

static void gui_mouse_press(uint32_t px, uint32_t py)
{
    int slot;
    uint32_t ids[WM_N];
    uint32_t count;
    wm_info_t wi;

    drag_slot = -1;
    resize_slot = -1;

    /* The topmost modal class that also blocks the taskbar (the message
     * box) answers first: a press on its button answers it, any other
     * press is swallowed so it cannot reach the window — or the taskbar —
     * below. */
    if (chrome_win_press(px, py, 1))
        return;

    if (chrome_in_taskbar(py))
    {
        /* The taskbar is chrome, not the modal: a click here closes an open
         * window menu first, then does its normal job. */
        menu_popup_close();
        if (chrome_in_start(px, py))
        {
            start_open = !start_open;
            menu_hover = -1;
            frame_dirty = 1;
            return;
        }
        count = desktop_task_ids(ids);
        slot = chrome_taskbtn_hit(px, py, count);
        if (slot >= 0)
            slot = (int)ids[slot];
        if (slot >= 0 && wm_get((uint32_t)slot, &wi) == 0)
        {
            /* XP: a minimized window restores, the active one minimizes,
             * anything else comes forward. */
            switch (wm_taskbtn_action(slot == wm_active(), wm_minimized((uint32_t)slot)))
            {
            case WM_TASK_RESTORE:
                wm_restore((uint32_t)slot);
                (void)wm_set_focus(slot);
                /* Restored windows repaint in the WM_PAINT shape: their
                 * surface survived, but 98 apps re-ink on show, and an app
                 * that deferred painting while hidden gets its cue. */
                if ((uint32_t)slot != WM_CONSOLE_ID)
                    gui_send_event((unsigned long)wm_owner((uint32_t)slot),
                                   GUI_EV_PAINT, (uint32_t)slot, 0u, 0u);
                break;
            case WM_TASK_MIN:
                wm_minimize((uint32_t)slot);
                break;
            default:
                wm_raise((uint32_t)slot);
                (void)wm_set_focus(slot);
                break;
            }
            start_open = 0;
            menu_hover = -1;
            frame_dirty = 1;
            return;
        }
        if (start_open)
        {
            start_open = 0;
            menu_hover = -1;
            frame_dirty = 1;
        }
        return;
    }

    /* The remaining modal classes (the Run dialog): OK runs, Cancel or
     * anywhere outside dismisses. Checked after the taskbar (which stays
     * live under Run) but before every other hit test, so the press that
     * closes it cannot also activate an icon or raise a window beneath. */
    if (chrome_win_press(px, py, 0))
        return;

    /* An open window menu is modal for one press: it either chooses a row,
     * switches bars or dismisses, and never also reaches what is underneath. */
    if (gui_menu_click(px, py))
        return;

    if (start_open)
    {
        /* A menu row runs its entry; a press anywhere else dismisses the
         * panel instead of also reaching the window it landed on. */
        int item = chrome_menu_hit(px, py);
        start_open = 0;
        menu_hover = -1;
        frame_dirty = 1;
        if (item < 0)
            return;
        start_menu_activate(item);
        return;
    }

    /* Desktop icons: a first press selects, a press on the already-selected
     * icon activates it. A press anywhere else clears the selection and
     * still reaches the window under the pointer. */
    {
        int ic = icon_hit(px, py);
        if (ic >= 0)
        {
            if (icon_selected == ic)
            {
                /* Activation clears the caption box the way XP drops the
                 * selection when the shortcut opens. */
                icon_selected = -1;
                desktop_icon_redraw((uint32_t)ic);
                if (ic == ICON_TRASH)
                    desktop_open_trash();
                else
                    desktop_open_explorer();
            }
            else
            {
                icon_selected = ic;
                desktop_icon_redraw((uint32_t)ic);
                frame_dirty = 1;
            }
            return;
        }
        if (icon_selected >= 0)
        {
            uint32_t was = (uint32_t)icon_selected;
            icon_selected = -1;
            desktop_icon_redraw(was);
            frame_dirty = 1;
        }
    }

    slot = wm_hit(px, py);
    if (slot < 0 || wm_get((uint32_t)slot, &wi) != 0)
    {
        /* A press on the wallpaper hands the keyboard back to the terminal.
         * The terminal is a window now, so its caption is what turns navy;
         * when it is minimized, no window owns the keyboard and the shell
         * still receives keys through the fallback in gui_handle_key(). */
        int want = -1;
        wm_info_t con;
        if (wm_get(WM_CONSOLE_ID, &con) == 0 && !wm_minimized(WM_CONSOLE_ID))
            want = (int)WM_CONSOLE_ID;
        if (wm_set_focus(want) == 0)
            frame_dirty = 1;
        return;
    }
    /* Focus follows the press, before any control inside the window acts on
     * it (so a click on Delete both focuses and deletes). */
    if (wm_set_focus(slot) == 0)
        frame_dirty = 1;
    /* A press on a frame border starts a resize. Checked before the menu
     * band and the caption: the side bands work at every height, exactly as
     * 98 lets the top corners resize even though the top edge is caption. */
    {
        int edge = wi.maximized ? 0 : wm_resize_edge(wi.x, wi.y, wi.w, wi.h, px, py);
        if (edge != 0)
        {
            wm_raise((uint32_t)slot);
            resize_slot = slot;
            resize_edge = edge;
            frame_dirty = 1;
            return;
        }
    }
    /* The non-client menu band sits between the caption and the client. A
     * press on a title opens (or toggles) its bar; a press on the band but
     * between titles closes any open menu. */
    if (wi.menubar && py >= wi.y + (uint32_t)CHROME_H &&
        py < wi.y + (uint32_t)CHROME_H + (uint32_t)CHROME_MENUBAR_H)
    {
        int bar = menu_bar_hit(&menus[slot], wi.x, wi.y, px, py);
        wm_raise((uint32_t)slot);
        if (bar < 0)
            menu_popup_close();
        else if (open_menu_win == slot && open_menu_bar == bar)
            menu_popup_close();
        else
            menu_popup_open(slot, bar);
        return;
    }
    if (py >= wi.y && py < wi.y + (uint32_t)CHROME_H)
    {
        int btn = chrome_btn_hit(wi.x, wi.y, wi.w, px, py);
        if (btn == CHROME_BTN_CLOSE)
        {
            /* The terminal is part of the machine, not an app: closing it
             * hides it in the taskbar instead of tearing down the shell.
             * A client app is told first, so it can exit with its window. */
            if ((uint32_t)slot == WM_CONSOLE_ID)
                wm_minimize((uint32_t)slot);
            else
                gui_close_window((uint32_t)slot);
            return;
        }
        if (btn == CHROME_BTN_MIN)
        {
            wm_minimize((uint32_t)slot);
            frame_dirty = 1;
            return;
        }
        if (btn == CHROME_BTN_MAX)
        {
            (void)gui_window_toggle_maximize((uint32_t)slot);
            frame_dirty = 1;
            return;
        }
        /* Double-click on the bare caption toggles maximize (98). Timed on
         * the RTC the tray clock already reads; with no RTC (both samples
         * zero) the desktop-icon rule takes over — a second press on the
         * same caption at the same spot toggles, whenever it comes. A real
         * drag clears the count either way. A maximized window's caption
         * cannot drag, so there the press only ever waits for the second
         * click. */
        {
            uint64_t now = clock_rtc_ns(rtc_regs);
            uint32_t dx = px >= cap_last_x ? px - cap_last_x : cap_last_x - px;
            uint32_t dy = py >= cap_last_y ? py - cap_last_y : cap_last_y - py;
            int timed = now != 0u && cap_last_ns != 0u && now >= cap_last_ns &&
                        now - cap_last_ns <= GUI_DBLCLICK_NS;
            int untimed = now == 0u && cap_last_ns == 0u;
            if (cap_last_slot == slot && dx <= 4u && dy <= 4u && (timed || untimed))
            {
                cap_last_slot = -1;
                (void)gui_window_toggle_maximize((uint32_t)slot);
                frame_dirty = 1;
                return;
            }
            cap_last_slot = slot;
            cap_last_x = px;
            cap_last_y = py;
            cap_last_ns = now;
        }
        if (wi.maximized)
        {
            wm_raise((uint32_t)slot);
            frame_dirty = 1;
            return;
        }
        /* Bare title bar: raise it and pick it up. */
        wm_raise((uint32_t)slot);
        drag_slot = slot;
        drag_dx = px - wi.x;
        drag_dy = py - wi.y;
        frame_dirty = 1;
        return;
    }
    wm_raise((uint32_t)slot);
    /* A client window's client area belongs to its app: translate to
     * client-local pixels (the space its painters use) and push the event.
     * The server keeps the frame, caption and close button, so the app never
     * implements window management. */
    if (gui_is_client((uint32_t)slot) &&
        px >= wm_client_x(wi.x) && py >= win_client_y(&wi) &&
        px < wm_client_x(wi.x) + wm_client_w(wi.w) &&
        py < win_client_y(&wi) + win_client_h(&wi))
    {
        uint32_t lx = px - wm_client_x(wi.x), ly = py - win_client_y(&wi);
        client_grab = slot;
        gui_send_event((unsigned long)wm_owner((uint32_t)slot), GUI_EV_MOUSE_DOWN,
                       (uint32_t)slot, (lx << 16) | ly, 1u);
        frame_dirty = 1;
        return;
    }
    frame_dirty = 1;
}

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

#endif /* GUI_HW_MOUSE_H */
