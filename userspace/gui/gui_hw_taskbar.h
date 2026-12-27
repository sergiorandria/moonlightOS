/*
 * gui_hw_taskbar.h - tray widgets, Start menu, Run dialog, cursor and desktop blit.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_TASKBAR_H
#define GUI_HW_TASKBAR_H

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

/* Menu entry glyphs: a monitor for File System, a blue help tile for
 * Help and Support. Both are painted inside a CHROME_MENU_GLYPH box, so
 * the label column never shifts between rows. */
static void menu_glyph(uint32_t gx, uint32_t gy, int which)
{
    /* The 16x16 copy of the app's own icon, centred in the 20px row box, so
     * a menu entry can never show a different picture than the desktop
     * shortcut it opens. */
    /* Row index -> the icon of the window that row opens. Calculator and
     * Minesweeper have no desktop shortcut in this build, so they draw a
     * 16px mark of their own instead of borrowing another app's art. */
    switch (which)
    {
    case 0:
        icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, icon_mycomputer, 1);
        break;
    case 1: /* Browser: a blue globe (a page with a meridian ring) */
        lfb_fill(gx + 2u, gy + 2u, 16u, 16u, WIN98_DARK);
        lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_CLIENT_BG);
        lfb_fill(gx + 5u, gy + 3u, 10u, 1u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 5u, gy + 16u, 10u, 1u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 4u, gy + 5u, 1u, 9u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 15u, gy + 5u, 1u, 9u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 9u, gy + 4u, 1u, 11u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 5u, gy + 9u, 10u, 1u, WIN98_FLAG_BLUE);
        break;
    case 2:
        icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, icon_file, 1);
        break;
    case 3: /* Calculator: a grey body with a 3x3 key grid and a blank display */
        lfb_fill(gx + 3u, gy + 2u, 14u, 16u, WIN98_DARK);
        lfb_fill(gx + 4u, gy + 3u, 12u, 14u, WIN98_FACE);
        lfb_fill(gx + 5u, gy + 4u, 10u, 4u, WIN98_CLIENT_BG);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++)
                lfb_fill(gx + 5u + (uint32_t)c * 4u, gy + 10u + (uint32_t)r * 2u, 3u, 1u,
                         WIN98_SHADOW);
        break;
    case 4: /* Minesweeper: the mine blob on the face grey */
        lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_FACE);
        lfb_fill(gx + 6u, gy + 6u, 8u, 8u, WIN98_DARK);
        lfb_fill(gx + 7u, gy + 5u, 6u, 10u, WIN98_DARK);
        lfb_fill(gx + 8u, gy + 8u, 2u, 2u, WIN98_HI);
        break;
    case 5: /* Paint: a white sheet with four colour dots and a brush */
        lfb_fill(gx + 2u, gy + 3u, 15u, 13u, WIN98_DARK);
        lfb_fill(gx + 3u, gy + 4u, 13u, 11u, WIN98_CLIENT_BG);
        lfb_fill(gx + 5u, gy + 6u, 3u, 3u, WIN98_FLAG_RED);
        lfb_fill(gx + 10u, gy + 6u, 3u, 3u, WIN98_FLAG_BLUE);
        lfb_fill(gx + 5u, gy + 10u, 3u, 3u, WIN98_FLAG_GREEN);
        lfb_fill(gx + 10u, gy + 10u, 3u, 3u, WIN98_FLAG_YELLOW);
        for (int k = 0; k < 5; k++)
            lfb_fill(gx + 12u + (uint32_t)k, gy + 14u - (uint32_t)k, 2u, 1u, WIN98_DARK);
        break;
    case 6: /* Solitaire: a navy card back with a red pip */
        lfb_fill(gx + 3u, gy + 2u, 12u, 16u, WIN98_DARK);
        lfb_fill(gx + 4u, gy + 3u, 10u, 14u, WIN98_CLIENT_BG);
        lfb_fill(gx + 5u, gy + 4u, 8u, 12u, WIN98_TITLE);
        lfb_fill(gx + 7u, gy + 7u, 4u, 4u, WIN98_FLAG_RED);
        lfb_fill(gx + 8u, gy + 6u, 2u, 1u, WIN98_FLAG_RED);
        break;
    case 7: /* Character Map: a 4x3 glyph grid on a white sheet */
        lfb_fill(gx + 2u, gy + 2u, 16u, 16u, WIN98_DARK);
        lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_CLIENT_BG);
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 4; c++)
                lfb_fill(gx + 5u + (uint32_t)c * 3u, gy + 5u + (uint32_t)r * 4u, 1u, 2u,
                         WIN98_TEXT);
        lfb_fill(gx + 5u, gy + 10u, 1u, 2u, WIN98_SELECT);
        break;
    default:
        icon_blit((uint32_t *)lfb, FB_WIDTH, gx + 2u, gy + 2u, icon_bin, 1);
        break;
    }
}

/* Start menu: a grey panel under a ramped title band, one band per row, and
 * a grey footer with the dismissal hint. The hover fill comes from
 * chrome_menu_hit() - the same geometry a click uses. */
/* A 16x16 "window with a prompt" mark for the Run row. It deliberately does
 * not reuse an app's icon: this row opens a text box, not an application. */
static void run_glyph(uint32_t gx, uint32_t gy)
{
    lfb_fill(gx + 2u, gy + 2u, 16u, 16u, WIN98_DARK);
    lfb_fill(gx + 3u, gy + 3u, 14u, 14u, WIN98_CLIENT_BG);
    glyph_span((uint32_t *)lfb, FB_WIDTH, gx + 6u, gy + 4u, '>', 1u, WIN98_TEXT, 0);
}

static void lfb_start_panel(int hover)
{
    uint32_t px = 2u, py = chrome_panel_y();
    uint32_t r;
    static const char *const labels[CHROME_MENU_N] = {
        "File System", "Browser", "Text Editor", "Calculator", "Minesweeper",
        "Paint", "Solitaire", "Character Map", "Trash", "Run...",
        "Restart", "Turn Off Computer"};

    lfb_fill(px, py, (uint32_t)CHROME_PANEL_W, (uint32_t)CHROME_PANEL_H, WIN98_FACE);
    lfb_title_band(px + 1u, py + 1u, (uint32_t)CHROME_PANEL_W - 2u,
                   (uint32_t)CHROME_PANEL_HEAD - 2u);
    ink_text((uint32_t *)lfb, FB_WIDTH, px + 6u, py + 3u, "MoonlightOS v2", 14u, WIN98_TITLE_FG, 1);
    /* 98 puts a hairline above the shutdown block; it has no icon column. */
    lfb_fill(px + 3u, chrome_menu_row_y((uint32_t)CHROME_MENU_LIFE) - 3u,
             (uint32_t)CHROME_PANEL_W - 6u, 1u, WIN98_SHADOW);

    for (r = 0; r < (uint32_t)CHROME_MENU_N; r++) /* bound: CHROME_MENU_N */
    {
        uint32_t ry = chrome_menu_row_y(r);
        uint32_t ty = ry + chrome_text_y((uint32_t)CHROME_MENU_ROW_H, (uint32_t)FONT_H);
        int hot = ((int)r == hover);
        if (hot)
            lfb_fill(px + 3u, ry, (uint32_t)CHROME_PANEL_W - 6u, (uint32_t)CHROME_MENU_ROW_H,
                     WIN98_SELECT);
        if (chrome_menu_is_app(r))
            menu_glyph(px + (uint32_t)CHROME_MENU_GLYPH_X,
                       ry + ((uint32_t)CHROME_MENU_ROW_H - (uint32_t)CHROME_MENU_GLYPH) / 2u, (int)r);
        else if (chrome_menu_action(r) == CHROME_MENU_ACT_RUN)
            run_glyph(px + (uint32_t)CHROME_MENU_GLYPH_X,
                      ry + ((uint32_t)CHROME_MENU_ROW_H - (uint32_t)CHROME_MENU_GLYPH) / 2u);
        ink_text((uint32_t *)lfb, FB_WIDTH, px + (uint32_t)CHROME_MENU_TEXT_X, ty, labels[r], 19u,
                 hot ? WIN98_SELECT_FG : WIN98_TEXT, 0);
    }

    lfb_fill(px + 3u, chrome_menu_foot_y() - 8u, (uint32_t)CHROME_PANEL_W - 6u, 1u, WIN98_SHADOW);
    ink_text((uint32_t *)lfb, FB_WIDTH, px + 6u,
             chrome_menu_foot_y() + chrome_text_y((uint32_t)CHROME_MENU_FOOT_H, (uint32_t)FONT_H),
             "Click outside to close", 22u, WIN98_TEXT, 0);
    /* 2px raised edge closes the panel, so it reads as a floating window. */
    lfb_bevel(px, py, (uint32_t)CHROME_PANEL_W, (uint32_t)CHROME_PANEL_H, 1);
}

/* ---- Run dialog (Start > Run...) --------------------------------------- *
 * The desktop's own command surface. It executes nothing itself: it resolves
 * a GUI name to the code that already opens that window, sends the two power
 * words down the power path (which TYPES them at the shell prompt - V2_POWER
 * stays init-only by design), and hands every other string to the same
 * console key path, so a command typed here behaves exactly like one typed at
 * the prompt: same parsing, same output, same errors.
 *
 * MODAL by construction: while it is open gui_handle_key() routes every key
 * here and returns, so a half-typed command cannot leak into the TTY, and a
 * press outside cancels WITHOUT also reaching the icon or window under the
 * pointer. */
static int run_open;
static uint32_t run_len;
static char run_text[CHROME_RUN_TEXT_MAX + 1];

static void lfb_run_dialog(void)
{
    uint32_t x = chrome_run_x(), y = chrome_run_y();
    uint32_t fx = chrome_run_field_x(), fy = chrome_run_field_y();
    uint32_t by = chrome_run_btn_y();
    uint32_t i;

    lfb_fill(x, y, (uint32_t)CHROME_RUN_W, (uint32_t)CHROME_RUN_H, WIN98_FACE);
    lfb_title_band(x + 1u, y + 1u, (uint32_t)CHROME_RUN_W - 2u, (uint32_t)CHROME_H - 2u);
    ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, "Run", 3u, WIN98_TITLE_FG, 1);
    /* 37 cells: the longest prompt that fits between the side insets at an
     * 8px advance (340 - 24 - 8 = 308px of room). */
    ink_text((uint32_t *)lfb, FB_WIDTH, x + 12u, y + 28u,
             "Type the name of a program or command.", 37u, WIN98_TEXT, 0);

    /* Sunken edit field: white page, the typed text, and the caret just past
     * it. The caret is painted here, so the dialog needs no timer to blink. */
    lfb_fill(fx, fy, chrome_run_field_w(), chrome_run_field_h(), WIN98_CLIENT_BG);
    lfb_bevel(fx, fy, chrome_run_field_w(), chrome_run_field_h(), 0);
    ink_text((uint32_t *)lfb, FB_WIDTH, fx + 4u, fy + chrome_text_y(chrome_run_field_h(), (uint32_t)FONT_H),
             run_text, run_len, WIN98_TEXT, 0);
    lfb_fill(fx + 4u + ui_text_w(run_text), fy + 4u, 1u, chrome_run_field_h() - 8u, WIN98_TEXT);

    for (i = 0; i < (uint32_t)CHROME_RUN_BTN_COUNT; i++) /* bound: 2 */
    {
        uint32_t bx = chrome_run_btn_x(i);
        const char *label = (i == (uint32_t)CHROME_RUN_BTN_OK) ? "OK" : "Cancel";
        uint32_t lw = ui_text_w(label);
        lfb_fill(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
        lfb_bevel(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, 1);
        ink_text((uint32_t *)lfb, FB_WIDTH, bx + ((uint32_t)CHROME_RUN_BTN_W - lw) / 2u,
                 by + chrome_text_y((uint32_t)CHROME_RUN_BTN_H, (uint32_t)FONT_H), label, 6u,
                 WIN98_TEXT, 0);
    }
    lfb_bevel(x, y, (uint32_t)CHROME_RUN_W, (uint32_t)CHROME_RUN_H, 1);
}

/* Case-insensitive equality against a lowercase literal (the dialog already
 * lowercases what it matched, so the table reads as written). */
static int run_eq(const char *s, const char *lit)
{
    while (*s && *s == *lit)
    {
        s++;
        lit++;
    }
    return *s == *lit;
}

static void run_close(void)
{
    if (!run_open)
        return;
    run_open = 0;
    run_len = 0;
    run_text[0] = '\0';
    frame_dirty = 1;
}

/* Resolve and run. The dialog is closed FIRST: acting may open a window (or
 * type a line that redraws the terminal), and a modal box left on top of the
 * result would hide it. */
static void run_submit(void)
{
    char cmd[CHROME_RUN_TEXT_MAX + 1];
    uint32_t i;
    if (!run_open)
        return;
    if (run_len == 0u)
    {
        run_close();
        return;
    }
    for (i = 0; i <= run_len; i++) /* bound: TEXT_MAX+1 */
        cmd[i] = run_text[i];
    for (i = 0; i < run_len; i++) /* bound: TEXT_MAX */
        if (cmd[i] >= 'A' && cmd[i] <= 'Z')
            cmd[i] = (char)(cmd[i] + 32);
    run_close();

    if (run_eq(cmd, "explorer") || run_eq(cmd, "computer") || run_eq(cmd, "my computer") ||
        run_eq(cmd, "files") || run_eq(cmd, "file system"))
        desktop_open_explorer();
    else if (run_eq(cmd, "edit") || run_eq(cmd, "editor") || run_eq(cmd, "notepad"))
        desktop_open_editor();
    else if (run_eq(cmd, "trash") || run_eq(cmd, "recycle bin"))
        desktop_open_trash();
    else if (run_eq(cmd, "calc") || run_eq(cmd, "calculator"))
        desktop_open_calc();
    else if (run_eq(cmd, "winmine") || run_eq(cmd, "minesweeper") || run_eq(cmd, "mines"))
        desktop_open_mines();
    else if (run_eq(cmd, "paint") || run_eq(cmd, "mspaint"))
        desktop_open_paint();
    else if (run_eq(cmd, "sol") || run_eq(cmd, "solitaire"))
        desktop_open_solitaire();
    else if (run_eq(cmd, "charmap") || run_eq(cmd, "character map"))
        desktop_open_charmap();
    else if (run_eq(cmd, "reboot") || run_eq(cmd, "restart"))
        desktop_power_request("reboot");
    else if (run_eq(cmd, "shutdown") || run_eq(cmd, "poweroff"))
        desktop_power_request("poweroff");
    else
        desktop_power_request(cmd); /* the shell runs it, exactly as typed */
    frame_dirty = 1;
}

/* One key press while the dialog is modal. Escape and a click outside cancel;
 * Enter runs; Backspace edits; printable ASCII appends up to the field. */
static void run_key(uint16_t code)
{
    char ch;
    if (code == 1u) /* KEY_ESC */
    {
        run_close();
        return;
    }
    if (code == 28u || code == 96u) /* KEY_ENTER, KEY_KPENTER */
    {
        run_submit();
        return;
    }
    if (code == 14u) /* KEY_BACKSPACE */
    {
        if (run_len > 0u)
            run_text[--run_len] = '\0';
        frame_dirty = 1;
        return;
    }
    /* Ctrl combos are not text (keycode_to_ascii would hand back 0x01..0x1A). */
    if (kbd_mods.ctrl)
        return;
    ch = keycode_to_ascii(code, &kbd_mods);
    if (ch < ' ' || ch >= 0x7F || run_len >= (uint32_t)CHROME_RUN_TEXT_MAX)
        return;
    run_text[run_len++] = ch;
    run_text[run_len] = '\0';
    frame_dirty = 1;
}

/* Draw the arrow into the back frame at the clamped pointer position. A
 * pure painter: it owns no pixels and restores nothing, because the frame
 * it draws on has just been composed from scratch. */
static void cursor_draw(void)
{
    int x = mouse.x, y = mouse.y;
    if (x > FB_WIDTH - CURSOR_PX)
        x = FB_WIDTH - CURSOR_PX;
    if (y > FB_HEIGHT - CURSOR_PX)
        y = FB_HEIGHT - CURSOR_PX;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    cursor_render(lfb, x, y);
}

/* Desktop-layer pixel for a fully composed frame. The console's pixels
 * live in its own surface now, so the desktop rectangle at its home rect
 * is plain wallpaper again — no substitution case remains. */
static uint32_t desktop_px(uint32_t x, uint32_t y)
{
    return fb[y * FB_WIDTH + x];
}

/* Desktop-layer copy for rows [y0, y1) of the back frame, leaving the
 * rectangles of the windows that will be painted on top untouched.
 *
 * The desktop surface is the bottom layer, so a plain full-frame copy paints
 * bare desktop over every window first and only then puts the windows back:
 * for as long as that walk takes, the screen shows the desktop with the
 * windows missing, which is the flash seen on a click. Skipping their rects
 * removes it - a window is drawn only by its own opaque painter, and the
 * pixels under it stay that window's until it moves or closes. */
static void lfb_blit_desktop(const wm_info_t *win, int n, uint32_t y0, uint32_t y1)
{
    uint32_t y;
    if (y0 > (uint32_t)FB_HEIGHT)
        y0 = (uint32_t)FB_HEIGHT;
    if (y1 > (uint32_t)FB_HEIGHT)
        y1 = (uint32_t)FB_HEIGHT;
    for (y = y0; y < y1; y++) /* bound: 600 */
    {
        uint32_t xs[WM_N], xe[WM_N];
        uint32_t cur = 0;
        int m = 0, k;
        /* Covered spans on this row, sorted by start. At most WM_N of them,
         * so insertion sort is the whole story. */
        for (k = 0; k < n; k++) /* bound: WM_N */
        {
            uint32_t s, e;
            int j;
            if (y < win[k].y || y >= win[k].y + win[k].h)
                continue;
            s = win[k].x;
            e = win[k].x + win[k].w;
            j = m;
            while (j > 0 && xs[j - 1] > s) /* bound: WM_N */
            {
                xs[j] = xs[j - 1];
                xe[j] = xe[j - 1];
                j--;
            }
            xs[j] = s;
            xe[j] = e;
            m++;
        }
        for (k = 0; k < m; k++) /* bound: WM_N */
        {
            uint32_t s = xs[k] > (uint32_t)FB_WIDTH ? (uint32_t)FB_WIDTH : xs[k];
            uint32_t e = xe[k] > (uint32_t)FB_WIDTH ? (uint32_t)FB_WIDTH : xe[k];
            for (; cur < s; cur++) /* bound: 800 */
                lfb[y * FB_WIDTH + cur] = desktop_px(cur, y);
            if (e > cur)
                cur = e; /* overlapping rects: the later end wins */
        }
        for (; cur < (uint32_t)FB_WIDTH; cur++) /* bound: 800 */
            lfb[y * FB_WIDTH + cur] = desktop_px(cur, y);
    }
}

/* Compose the frame: terminal surface, then windows bottom-to-top, then the
 * pointer. Only paint-order matters; the terminal surface keeps the pixels
 * windows cover, so raising/destroying one always recomposes correctly.
 *
 * DOUBLE BUFFERED (S4g): the whole frame is always composed into the BACK
 * frame and only then flipped into view with one VBE Y_OFFSET write. Nothing
 * is painted onto the scanout buffer, so no intermediate state can be seen -
 * which is exactly the flicker a single-buffer compositor showed on every
 * click, drag or typed line (the frame went out over MMIO piece by piece
 * while the display was reading it). The back frame is one frame stale, so a
 * partial repaint is impossible by construction: every present is a full
 * recompose, and damage tracking only decides WHEN to compose. */

#endif /* GUI_HW_TASKBAR_H */
