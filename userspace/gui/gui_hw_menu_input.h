/*
 * gui_hw_menu_input.h - window menu popup state, click and hover routing.
 *
 * Verbatim split from gui_hw_mouse.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_MENU_INPUT_H
#define GUI_HW_MENU_INPUT_H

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

#endif /* GUI_HW_MENU_INPUT_H */
