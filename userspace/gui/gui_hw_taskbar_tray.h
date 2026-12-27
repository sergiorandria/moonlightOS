/*
 * gui_hw_taskbar_tray.h - tray status glyphs and taskbar strip painter.
 *
 * Verbatim split from gui_hw_taskbar.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_TASKBAR_TRAY_H
#define GUI_HW_TASKBAR_TRAY_H

/* Status widgets: a 16px keyboard and mouse, inked when the transport is
 * bound and dimmed when it is not. Drawing the absent state - rather than
 * dropping the widget - is what makes the tray a status area: the shape says
 * which device the slot is for, the tone says whether it works. */
static void tray_kbd_glyph(uint32_t x, uint32_t y, int on)
{
    uint32_t ink = on ? WIN98_TEXT : WIN98_TEXT_DIS;
    uint32_t body = on ? WIN98_CLIENT_BG : WIN98_FACE;
    uint32_t r, c;

    lfb_fill(x, y + 3u, 15u, 10u, WIN98_SHADOW); /* 1px outline */
    lfb_fill(x + 1u, y + 4u, 13u, 8u, body);
    for (r = 0; r < 2u; r++)       /* bound: 2 key rows */
        for (c = 0; c < 5u; c++)   /* bound: 5 key columns */
            lfb_fill(x + 2u + c * 2u, y + 5u + r * 2u, 1u, 1u, ink);
    lfb_fill(x + 4u, y + 9u, 7u, 1u, ink); /* space bar */
}

static void tray_mouse_glyph(uint32_t x, uint32_t y, int on)
{
    uint32_t ink = on ? WIN98_TEXT : WIN98_TEXT_DIS;
    uint32_t body = on ? WIN98_CLIENT_BG : WIN98_FACE;

    lfb_fill(x + 3u, y + 2u, 10u, 13u, WIN98_SHADOW); /* 1px outline */
    lfb_fill(x + 4u, y + 3u, 8u, 11u, body);
    lfb_fill(x + 7u, y + 3u, 1u, 3u, ink); /* split between the buttons */
    lfb_fill(x + 4u, y + 6u, 8u, 1u, ink); /* under the buttons */
    lfb_fill(x + 7u, y + 9u, 1u, 3u, ink); /* wheel slot */
}

/* Taskbar strip order: slot id ascending. A window keeps its button position
 * for as long as it lives, so a press always lands on the window the user
 * sees there. (Win98 appends new buttons to the strip; a fixed slot table
 * gives the same stability for the eight windows this desktop can host.) */
static uint32_t desktop_task_ids(uint32_t *ids)
{
    uint32_t n = 0, i;
    wm_info_t wi;
    for (i = 0; i < (uint32_t)WM_N; i++) /* bound: WM_N */
        if (wm_get(i, &wi) == 0)
            ids[n++] = i;
    return n;
}

/* Taskbar: a flat grey bar under a 1px white edge, the Start button on the
 * left, one button per open window, and the notification area on the right.
 * Painted after the windows every frame, so it is always the topmost chrome. */
static void lfb_taskbar(void)
{
    uint32_t ty = (uint32_t)CHROME_WORK_H;
    uint32_t i, count, tw;
    uint32_t ids[WM_N];
    int active_slot = wm_active();

    lfb_fill(0, ty, FB_WIDTH, (uint32_t)CHROME_TASKBAR_H, WIN98_FACE);
    lfb_fill(0, ty, FB_WIDTH, 1u, WIN98_HI);

    /* Start button: raised grey, four-colour flag, bold black label. While
     * the menu is open it reads pressed into the bar, as 98 latches it. */
    {
        uint32_t sx = 2u, sy = ty + 3u, sh = (uint32_t)CHROME_TASKBAR_H - 6u;
        lfb_fill(sx, sy, (uint32_t)CHROME_START_W, sh, WIN98_FACE);
        lfb_bevel(sx, sy, (uint32_t)CHROME_START_W, sh, !start_open);
        lfb_fill(chrome_flag_x(sx), sy + 5u, 6u, 6u, WIN98_FLAG_RED);
        lfb_fill(chrome_flag_x(sx) + 7u, sy + 5u, 6u, 6u, WIN98_FLAG_GREEN);
        lfb_fill(chrome_flag_x(sx), sy + 12u, 6u, 6u, WIN98_FLAG_BLUE);
        lfb_fill(chrome_flag_x(sx) + 7u, sy + 12u, 6u, 6u, WIN98_FLAG_YELLOW);
        ink_text((uint32_t *)lfb, FB_WIDTH, chrome_start_text_x(sx),
                 sy + chrome_text_y(sh, (uint32_t)FONT_H), "Start", 5u, WIN98_TEXT, 1);
    }

    /* One button per open window, sharing the strip's width. The active
     * window's button is pressed in; a minimized window keeps a raised one,
     * because that button is what brings it back. */
    count = desktop_task_ids(ids);
    tw = chrome_taskbtn_w(count);
    for (i = 0; i < count; i++) /* bound: WM_N */
    {
        wm_info_t wi;
        uint32_t id = ids[i];
        uint32_t bx = chrome_taskbtn_x(i, count);
        uint32_t by = ty + 4u;
        uint32_t bh = (uint32_t)CHROME_TASKBAR_H - 8u;
        uint32_t tc = (tw > 10u) ? (tw - 10u) / 8u : 0u;
        int down;
        if (wm_get(id, &wi) != 0)
            continue;
        down = ((int)id == active_slot) && !wm_minimized(id);
        lfb_fill(bx, by, tw, bh, WIN98_FACE);
        lfb_bevel(bx, by, tw, bh, !down);
        if (tc > 0u)
            ink_text((uint32_t *)lfb, FB_WIDTH, bx + 5u,
                     by + chrome_text_y(bh, (uint32_t)FONT_H), wi.title, tc, WIN98_TEXT, 0);
    }

    /* Notification area: status widgets, a groove, then the time of day.
     * Everything in it is state this server owns - the transports it bound
     * and the RTC it reads - so the strip reports rather than decorates. */
    {
        uint32_t tx = chrome_tray_x();
        uint32_t ih = (uint32_t)CHROME_TASKBAR_H - 6u;
        uint32_t iy = ty + 3u;
        uint32_t icon_y = iy + (ih - (uint32_t)CHROME_TRAY_ICON_W) / 2u;
        uint32_t cw = ui_text_w(tray_clock);

        lfb_bevel(tx + 1u, iy, (uint32_t)CHROME_TRAY_W - 2u, ih, 0);
        tray_kbd_glyph(chrome_tray_icon_x(0), icon_y, kbd_ready);
        tray_mouse_glyph(chrome_tray_icon_x(1), icon_y, mouse_ready);
        /* 1px groove (shadow then highlight): the bar's own relief in
         * miniature, so the clock reads as a field of its own. */
        lfb_fill(tx + (uint32_t)CHROME_TRAY_SEP_X, iy + 4u, 1u, ih - 8u, WIN98_SHADOW);
        lfb_fill(tx + (uint32_t)CHROME_TRAY_SEP_X + 1u, iy + 4u, 1u, ih - 8u, WIN98_HI);
        /* Right-aligned: "9:05 PM" and "12:59 PM" share the same right
         * edge, so the tray never shifts when the hour grows. */
        ink_text((uint32_t *)lfb, FB_WIDTH, chrome_tray_clock_right() - cw,
                 ty + chrome_text_y((uint32_t)CHROME_TASKBAR_H, (uint32_t)FONT_H), tray_clock, 8u,
                 WIN98_TEXT, 0);
    }
}

#endif /* GUI_HW_TASKBAR_TRAY_H */
