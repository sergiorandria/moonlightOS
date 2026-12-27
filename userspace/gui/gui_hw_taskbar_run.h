/*
 * gui_hw_taskbar_run.h - Run dialog state, painter and command dispatch.
 *
 * Verbatim split from gui_hw_taskbar.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_TASKBAR_RUN_H
#define GUI_HW_TASKBAR_RUN_H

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

#endif /* GUI_HW_TASKBAR_RUN_H */
