/*
 * gui_hw_keyboard.h - input transport probe, keyboard handling and input events.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_KEYBOARD_H
#define GUI_HW_KEYBOARD_H

/* Confirm the discovered VirtIO input transports (device ID 18). The kernel
 * maps EXACTLY the transport it discovered for each device in its own
 * window at KBD_MMIO_UVA / MOUSE_MMIO_UVA (R1.2), so each is a one-page
 * identity check, not a scan. An absent device maps a read-only zero page,
 * so the probe reads zeros and leaves that pointer NULL. Returns (mouse in
 * *m, kbd in *k); either may be NULL if not found. */
static void gui_find_input(volatile uint32_t **m, volatile uint32_t **k)
{
    volatile uint32_t *mk = (volatile uint32_t *)MOUSE_MMIO_UVA;
    volatile uint32_t *kk = (volatile uint32_t *)KBD_MMIO_UVA;
    *m = (volatile uint32_t *)0;
    *k = (volatile uint32_t *)0;
    if (mk[0] == 0x74726976u && mk[1] == 2u && mk[2] == 18u)
        *m = mk;
    if (kk[0] == 0x74726976u && kk[1] == 2u && kk[2] == 18u)
        *k = kk;
}

/* ---- keyboard event handler ------------------------------------------- */

/* Keys while a window menu is open: arrows move between bars/rows, Enter
 * chooses, Esc closes, a mnemonic letter chooses its row, anything else
 * dismisses the menu and is swallowed (98 does the same). Returns 1 because
 * the menu owns every key while it is up. */
static int gui_menu_key(uint16_t code)
{
    char ch;

    if (open_menu_win < 0)
        return 0;
    if (code == KEY_ESC)
    {
        menu_popup_close();
        return 1;
    }
    if (code == KEY_LEFT || code == KEY_RIGHT)
    {
        int n = (int)menus[open_menu_win].nbars;
        if (n > 0)
        {
            int bar = (open_menu_bar + (code == KEY_LEFT ? n - 1 : 1)) % n;
            menu_popup_open(open_menu_win, bar);
        }
        return 1;
    }
    if (code == KEY_UP || code == KEY_DOWN)
    {
        int nx = menu_item_next(&menus[open_menu_win], (uint32_t)open_menu_bar,
                                open_menu_item, code == KEY_UP ? -1 : 1);
        if (nx >= 0 && nx != open_menu_item)
        {
            open_menu_item = nx;
            frame_dirty = 1;
        }
        return 1;
    }
    if (code == KEY_ENTER || code == 96 /* KEY_KPENTER */ || code == KEY_SPACE)
    {
        menu_popup_activate();
        return 1;
    }
    ch = keycode_to_ascii(code, &kbd_mods);
    if (ch != 0)
    {
        int item = menu_item_mnemonic(&menus[open_menu_win], (uint32_t)open_menu_bar, ch);
        if (item >= 0)
        {
            open_menu_item = item;
            menu_popup_activate();
            return 1;
        }
    }
    menu_popup_close();
    return 1;
}

static void gui_handle_key(uint16_t code, uint32_t value)
{
    int pressed = (value != 0); /* 2 is the Linux input repeat value */
    /* Live-key marker: the only UART proof that the input path
     * (virtio-input -> gui -> console -> tty -> shell) reached userspace, so
     * it must appear once. It used to print per event, which turned every
     * keystroke into a line on the boot terminal; once is what the gate needs
     * and all a dmesg-like log should carry (tools/verify.sh pins it). */
    static int key_announced;
    u_log_once(&key_announced, "GUI: KEY\n");
    update_modifiers(&kbd_mods, code, pressed);

    /* Chrome-owned modals first (message box, then Run dialog, topmost
     * first): Enter answers OK and Esc answers Cancel (or OK when there
     * is no Cancel); the Run dialog owns every key while it is open, so a
     * half-typed command can never reach the TTY. Releases are dropped by
     * both — there is nothing for the console to un-press. */
    if (chrome_win_key(code, pressed))
        return;

    /* An open window menu owns every key until it closes: a press acts on
     * it and a release is swallowed so the app never sees half a gesture. */
    if (open_menu_win >= 0)
    {
        if (pressed)
            (void)gui_menu_key(code);
        return;
    }

    /* Start menu by keyboard: Ctrl+Esc opens it (the shortcut 98 has always
     * had), the arrows move the highlight, Enter runs the highlighted row and
     * Esc closes it. Without this the menu would be mouse-only, which also
     * meant no QEMU script could ever reach a program in it. */
    if (pressed && kbd_mods.ctrl && code == KEY_ESC)
    {
        start_open = !start_open;
        menu_hover = -1;
        frame_dirty = 1;
        return;
    }
    if (start_open)
    {
        if (!pressed)
            return; /* the menu owns the release events too */
        if (code == KEY_ESC)
        {
            start_open = 0;
            menu_hover = -1;
            frame_dirty = 1;
            return;
        }
        if (code == KEY_UP || code == KEY_DOWN)
        {
            int n = (int)CHROME_MENU_N;
            menu_hover = (menu_hover < 0) ? 0 : (menu_hover + (code == KEY_UP ? n - 1 : 1)) % n;
            frame_dirty = 1;
            return;
        }
        if (code == KEY_ENTER || code == 96 /* KEY_KPENTER */)
        {
            int item = menu_hover;
            start_open = 0;
            menu_hover = -1;
            frame_dirty = 1;
            if (item >= 0)
                start_menu_activate(item);
            return;
        }
        /* Any other key dismisses the menu and still does its normal job. */
        start_open = 0;
        menu_hover = -1;
        frame_dirty = 1;
    }

    /* Alt+letter opens the matching title of the focused window's menu, the
     * other half of 98's menu keyboard model (the arrows then move inside
     * it). Only a window that declared a menu can claim the key; everything
     * else falls through to the shortcuts and the app. */
    if (pressed && kbd_mods.alt && !kbd_mods.ctrl)
    {
        char ach = keycode_to_ascii(code, &kbd_mods);
        int foc = wm_focused();
        wm_info_t fwi;
        if (ach != 0 && ach != ' ' && foc >= 0 && wm_get((uint32_t)foc, &fwi) == 0 &&
            fwi.menubar)
        {
            int bar = menu_bar_mnemonic(&menus[foc], ach);
            if (bar >= 0)
            {
                (void)wm_set_focus(foc);
                menu_popup_open(foc, bar);
                return;
            }
        }
    }

    /* Desktop shortcuts the display server consumes instead of forwarding.
     * Alt+Tab raises the BOTTOM window, which cycles the stack; Alt+F4 closes
     * the active one. Both return without a console event so the shell never
     * sees a stray Ctrl/Alt code it would render as garbage. */
    if (pressed && kbd_mods.alt && code == 15u) /* KEY_TAB */
    {
        uint32_t ids[WM_N];
        if (wm_order(ids, WM_N) > 1)
        {
            wm_raise(ids[0]);
            (void)wm_set_focus((int)ids[0]); /* the raised window takes keys */
            frame_dirty = 1;
        }
        return;
    }
    if (pressed && kbd_mods.alt && code == 62u) /* KEY_F4 */
    {
        /* The focused window is what the user means; fall back to the
         * topmost one when the desktop holds focus. */
        int act = wm_focused();
        if (act < 0)
            act = wm_active();
        if (act >= 0)
        {
            /* Alt+F4 on the terminal hides it; the shell keeps running.
             * A client app is told before its window goes away. */
            if ((uint32_t)act == WM_CONSOLE_ID)
                wm_minimize((uint32_t)act);
            else
                gui_close_window((uint32_t)act);
            frame_dirty = 1;
        }
        return;
    }

    /* A focused client window owns every key event, press and release,
     * because a real control needs both (a held arrow, a mod-click). The
     * server never interprets these keys: the app's own model does. */
    {
        int foc = wm_focused();
        if (foc >= 0 && gui_is_client((uint32_t)foc))
        {
            uint32_t mods = 0;
            if (kbd_mods.shift)
                mods |= KEY_MOD_SHIFT;
            if (kbd_mods.ctrl)
                mods |= KEY_MOD_CTRL;
            if (kbd_mods.alt)
                mods |= KEY_MOD_ALT;
            gui_send_event((unsigned long)wm_owner((uint32_t)foc), GUI_EV_KEY,
                           (uint32_t)foc, (uint32_t)code,
                           (uint32_t)value | (mods << 16));
            return;
        }
    }

    /* Paste into the console: with no client window focused, Ctrl+V types
     * the clipboard at the prompt through the same key path as the
     * keyboard (gui_send_key_event per character). A focused client gets
     * the chord itself and pastes (or not) on its own. */
    if (pressed && kbd_mods.ctrl && code == KEY_V && clip_len > 0u)
    {
        uint32_t i;
        for (i = 0; i < clip_len; i++) /* bound: GUI_CLIP_MAX */
            gui_send_key_event(0, (uint32_t)(uint8_t)clip_buf[i], 0u, 1u);
        return;
    }

    /* Build modifier flags for IPC message */
    uint32_t mod_flags = 0;
    if (kbd_mods.shift)
        mod_flags |= KEY_MOD_SHIFT;
    if (kbd_mods.ctrl)
        mod_flags |= KEY_MOD_CTRL;
    if (kbd_mods.alt)
        mod_flags |= KEY_MOD_ALT;

    /* Get ASCII character (0 if non-printable) */
    char ch = keycode_to_ascii(code, &kbd_mods);

    /* Forward key event to Console service via IPC */
    gui_send_key_event(code, (uint32_t)(uint8_t)ch, mod_flags, pressed ? 1 : 0);

    /* No local echo: the TTY layer echoes through the console render
     * path at the authoritative cursor. A local echo here races it at
     * a stale cursor (text appears lines above, overwriting output). */
}

/* One input event, routed by TYPE rather than by which transport carried
 * it. Both dev-18 transports are polled through this path, because which
 * one QEMU hands the pointer slot depends on device attach order and on
 * the backend (a virtio-tablet and a virtio-mouse are the same device ID).
 * Deciding here means a pointer attached in either slot still moves the
 * cursor and clicks, and a keyboard in either slot still types: the
 * kernel keeps owning discovery and routing, this server owns meaning. */
static void gui_input_event(const volatile struct virtio_input_event *ev, int *moved)
{
    if (ev->type == EV_REL)
    {
        if (ev->code == REL_X)
            mouse_move(&mouse, (int32_t)ev->value, 0);
        if (ev->code == REL_Y)
            mouse_move(&mouse, 0, (int32_t)ev->value);
        *moved = 1;
        gui_pointer_moved();
    }
    else if (ev->type == EV_ABS)
    {
        /* Absolute pointer (virtio-tablet): the device names the
         * position, so the host cursor maps 1:1 with no grab - what makes
         * the pointer work in a QEMU window and over VNC. */
        if (ev->code == ABS_X || ev->code == ABS_Y)
        {
            mouse_abs(&mouse, ev->code, ev->value);
            *moved = 1;
            gui_pointer_moved();
        }
    }
    else if (ev->type == EV_KEY)
    {
        if (ev->code >= BTN_LEFT && ev->code <= BTN_MIDDLE)
        {
            int was_down = mouse.left;
            int was_right = mouse.right;
            mouse_button(&mouse, ev->code, ev->value != 0);
            /* A fresh left press drives the chrome: taskbar, control
             * buttons, title-bar raise/drag. Releasing drops whatever the
             * press picked up. */
            if (mouse.left && !was_down)
                gui_mouse_press((uint32_t)mouse.x, (uint32_t)mouse.y);
            /* A fresh right press is Minesweeper's flag gesture; no other
             * window on this desktop has a context menu to open. */
            if (mouse.right && !was_right)
                gui_mouse_press_right((uint32_t)mouse.x, (uint32_t)mouse.y);
            if (!mouse.left)
            {
                /* A client that took the press also gets the release, even
                 * if the pointer left its rectangle: a button that never
                 * sees the up event would stay latched. */
                if (was_down && client_grab >= 0)
                {
                    wm_info_t cw;
                    if (wm_get((uint32_t)client_grab, &cw) == 0 &&
                        gui_is_client((uint32_t)client_grab))
                    {
                        int32_t lx = (int32_t)mouse.x - (int32_t)wm_client_x(cw.x);
                        int32_t ly = (int32_t)mouse.y - (int32_t)win_client_y(&cw);
                        if (lx < 0)
                            lx = 0;
                        if (ly < 0)
                            ly = 0;
                        gui_send_event((unsigned long)wm_owner((uint32_t)client_grab),
                                       GUI_EV_MOUSE_UP, (uint32_t)client_grab,
                                       ((uint32_t)lx << 16) | (uint32_t)ly, 1u);
                    }
                    client_grab = -1;
                }
                /* The final size must reach the owner even when a fast drag
                 * filled its event queue with per-step GUI_EV_SIZE events:
                 * a slow app would otherwise keep painting the old client.
                 * The duplicate is harmless (app_resize_window ignores an
                 * unchanged size). */
                if (resize_slot >= 0)
                {
                    gui_resize_notify((uint32_t)resize_slot);
                    resize_slot = -1;
                }
                drag_slot = -1;
            }
        }
        else
        {
            gui_handle_key(ev->code, ev->value);
        }
    }
}

#endif /* GUI_HW_KEYBOARD_H */
