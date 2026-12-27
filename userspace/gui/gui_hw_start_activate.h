/*
 * gui_hw_start_activate.h - Start-menu row activation dispatch.
 *
 * Verbatim split from gui_hw_mouse.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_START_ACTIVATE_H
#define GUI_HW_START_ACTIVATE_H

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

#endif /* GUI_HW_START_ACTIVATE_H */
