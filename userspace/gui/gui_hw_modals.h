/*
 * gui_hw_modals.h - chrome modal registry and common file dialog.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_MODALS_H
#define GUI_HW_MODALS_H

/* ---- chrome-owned modal windows: the registry ------------------------- *
 * Server-owned dialogs (message box, Run dialog, future file dialogs) are
 * not WM windows: they have no surface, no z-order slot and no owner app.
 * What they share is a lifecycle the input paths must respect — while one
 * is open it paints last, swallows presses and keys, and blocks input to
 * everything below it. That lifecycle is this table, so adding a modal is
 * one descriptor (open test + paint + press + key), not another branch
 * scattered through gui_mouse_press/gui_handle_key.
 *
 * Order is paint order (bottom first); input scans it topmost-first, so
 * the LAST open entry wins, exactly as the hand-written branches did.
 * `over_taskbar` marks the entries that also swallow taskbar presses (the
 * message box): they are dispatched before the taskbar hit test, the rest
 * after it (the Run dialog still lets the taskbar work). The Start panel
 * and window-menu popups are deliberately not here: they are non-modal
 * overlays coupled to the taskbar/menu state, not dialogs. */

static int mbox_is_open(void) { return mbox_open; }
static int run_is_open(void) { return run_open; }

static int mbox_press(uint32_t px, uint32_t py)
{
    int b = chrome_mbox_btn_hit(px, py, mbox_buttons);
    if (b == (int)CHROME_MBOX_BTN_OK)
        mbox_close(GUI_MBOX_OK);
    else if (b == (int)CHROME_MBOX_BTN_CANCEL)
        mbox_close(GUI_MBOX_CANCEL);
    return 1; /* modal: any other press is swallowed here too */
}

static int mbox_key(uint16_t code, int pressed)
{
    if (!pressed)
        return 1; /* releases are dropped, as the Run dialog does */
    if (code == KEY_ESC)
        mbox_close(mbox_buttons > 1u ? GUI_MBOX_CANCEL : GUI_MBOX_OK);
    else if (code == KEY_ENTER || code == 96 /* KEY_KPENTER */ || code == KEY_SPACE)
        mbox_close(GUI_MBOX_OK);
    return 1;
}

static int run_press(uint32_t px, uint32_t py)
{
    if (chrome_run_btn_hit(px, py) == (int)CHROME_RUN_BTN_OK)
        run_submit();
    else
        run_close();
    return 1;
}

static int run_key_wrap(uint16_t code, int pressed)
{
    if (pressed)
        run_key(code);
    return 1;
}

/* ---- common file dialog (open/save) ------------------------------------- *
 * A registry modal over the fixed explorer tree: the current folder's live
 * children, a name field, Up navigation and Accept/Cancel. Clicking a
 * folder navigates into it; clicking a file selects it into the field;
 * typing edits the field; Enter (or Accept) resolves the field against the
 * folder — a bare name becomes <folder>/<name>, a name with a '/' is taken
 * as typed. Open mode accepts only names that resolve to a live file here
 * (Enter on a selected folder navigates instead); Save accepts any name.
 * The answer is GUI_EV_FILEDLG to the owner, the path fetched afterwards
 * with GUI_RPC_FILEDLG_GET. There is no directory reading behind this: the
 * tree is the same fixed table File System shows, which is also all an
 * app could do with a name today (Editor saves by name through the
 * console; nothing here reads file contents back). */

static ex_state_t fdlg_ex;
static int fdlg_open_flag;
static uint32_t fdlg_mode = GUI_FDLG_OPEN;
static uint32_t fdlg_win;
static unsigned long fdlg_owner;
static char fdlg_name[CHROME_FDLG_NAME_MAX + 1];
static uint32_t fdlg_len;
static int fdlg_sel = -1;
static char fdlg_result[128];
static uint32_t fdlg_result_len;

static void fdlg_begin(uint32_t mode, uint32_t win, unsigned long sender)
{
    ex_init(&fdlg_ex);
    fdlg_mode = mode == GUI_FDLG_SAVE ? GUI_FDLG_SAVE : GUI_FDLG_OPEN;
    fdlg_win = win;
    fdlg_owner = sender;
    fdlg_len = 0u;
    fdlg_name[0] = '\0';
    fdlg_sel = -1;
    fdlg_result_len = 0u;
    fdlg_result[0] = '\0';
    fdlg_open_flag = 1;
    frame_dirty = 1;
}

static int fdlg_is_open(void) { return fdlg_open_flag; }

static void fdlg_close(uint32_t result)
{
    unsigned long owner = fdlg_owner;
    uint32_t win = fdlg_win;
    if (!fdlg_open_flag)
        return;
    fdlg_open_flag = 0;
    frame_dirty = 1;
    if (owner != 0u)
        gui_send_event(owner, GUI_EV_FILEDLG, win, result, 0u);
}

/* The owning window died while its dialog was up: close with no event. */
static void fdlg_cancel_for(uint32_t win)
{
    if (fdlg_open_flag && fdlg_win == win)
    {
        fdlg_open_flag = 0;
        frame_dirty = 1;
    }
}

static void fdlg_get(uint32_t off, unsigned long sender, int silent)
{
    uint64_t v = (uint64_t)fdlg_result_len << 48;
    uint32_t i;

    if (off > fdlg_result_len)
        off = fdlg_result_len;
    for (i = 0; i < 6u && off + i < fdlg_result_len; i++) /* bound: 6 */
        v |= (uint64_t)(uint8_t)fdlg_result[off + i] << (8u * i);
    window_reply(sender, (long)v, silent);
}

static void fdlg_set_field(const char *s)
{
    uint32_t n = 0;
    while (s[n] != '\0' && n < (uint32_t)CHROME_FDLG_NAME_MAX) /* bound: NAME_MAX */
        n++;
    for (fdlg_len = 0; fdlg_len < n; fdlg_len++) /* bound: NAME_MAX */
        fdlg_name[fdlg_len] = s[fdlg_len];
    fdlg_name[fdlg_len] = '\0';
}

/* Resolve the field/selction into fdlg_result. 1 = acceptable (the caller
 * closes OK), 0 = not yet (folder navigation may have happened). */
static int fdlg_accept(void)
{
    char chosen[CHROME_FDLG_NAME_MAX + 1];
    uint32_t n = 0, i, count;
    uint32_t sel_id = EX_NONE;

    count = ex_child_count(&fdlg_ex, fdlg_ex.folder);
    if (fdlg_sel >= 0 && (uint32_t)fdlg_sel < count)
        sel_id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, (uint32_t)fdlg_sel);

    /* Enter on a selected folder navigates into it (open mode idiom),
     * unless the user typed a different name over it. */
    if (sel_id != (uint32_t)EX_NONE && ex_is_folder(sel_id))
    {
        const char *nm = ex_name(sel_id);
        uint32_t k = 0;
        int match = 1;
        while (k < fdlg_len && nm[k] != '\0')
        {
            if (nm[k] != fdlg_name[k])
                match = 0;
            k++;
        }
        if (nm[k] != '\0')
            match = 0;
        if (fdlg_len == 0u || match)
        {
            ex_goto(&fdlg_ex, sel_id);
            fdlg_sel = -1;
            fdlg_set_field("");
            frame_dirty = 1;
            return 0;
        }
    }

    if (fdlg_len > 0u)
    {
        for (i = 0; i < fdlg_len; i++) /* bound: NAME_MAX */
            chosen[n++] = fdlg_name[i];
    }
    else if (sel_id != (uint32_t)EX_NONE && !ex_is_folder(sel_id))
    {
        const char *nm = ex_name(sel_id);
        while (nm[n] != '\0' && n < (uint32_t)CHROME_FDLG_NAME_MAX) /* bound: NAME_MAX */
            n++;
        for (i = 0; i < n; i++) /* bound: NAME_MAX */
            chosen[i] = nm[i];
    }
    if (n == 0u)
        return 0;
    chosen[n] = '\0';

    if (fdlg_mode == GUI_FDLG_OPEN && chosen[0] != '/')
    {
        /* A relative name must be a live file in this folder. An absolute
         * path is taken as typed: the dialog's tree is the fixed explorer
         * table, while real files live in the shell's table, and the
         * readback capture surfaces the shell's own verdict. */
        const char *base = chosen;
        const char *p = chosen;
        uint32_t r;
        int found = 0;
        while (*p != '\0')
        {
            if (*p == '/')
                base = p + 1;
            p++;
        }
        for (r = 0; r < count; r++) /* bound: folder children */
        {
            uint32_t id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, r);
            const char *nm = ex_name(id);
            uint32_t k = 0;
            if (ex_is_folder(id))
                continue;
            while (nm[k] != '\0' && base[k] != '\0' && nm[k] == base[k])
                k++;
            if (nm[k] == '\0' && base[k] == '\0')
            {
                found = 1;
                break;
            }
        }
        if (!found)
            return 0;
    }

    /* Build the result path: a leading '/' is taken as typed. */
    fdlg_result_len = 0u;
    if (chosen[0] != '/')
    {
        char path[64];
        ex_path(&fdlg_ex, path, (uint32_t)sizeof(path));
        for (i = 0; path[i] != '\0' && fdlg_result_len < sizeof(fdlg_result) - 1u; i++)
            fdlg_result[fdlg_result_len++] = path[i]; /* bound: result cap */
        if (fdlg_result_len > 0u && fdlg_result[fdlg_result_len - 1u] != '/' &&
            fdlg_result_len < sizeof(fdlg_result) - 1u)
            fdlg_result[fdlg_result_len++] = '/';
    }
    for (i = 0; chosen[i] != '\0' && fdlg_result_len < sizeof(fdlg_result) - 1u; i++)
        fdlg_result[fdlg_result_len++] = chosen[i]; /* bound: result cap */
    fdlg_result[fdlg_result_len] = '\0';
    return fdlg_result_len > 0u;
}

static void fdlg_try_accept(void)
{
    if (fdlg_accept())
        fdlg_close(GUI_FDLG_OK);
    frame_dirty = 1;
}

static void lfb_fdlg(void)
{
    uint32_t x = chrome_fdlg_x(), y = chrome_fdlg_y();
    uint32_t lx = chrome_fdlg_list_x(), ly = chrome_fdlg_list_y();
    uint32_t lw = chrome_fdlg_list_w(), lh = chrome_fdlg_list_h();
    uint32_t fy = chrome_fdlg_field_y(), by = chrome_fdlg_btn_y();
    uint32_t count = ex_child_count(&fdlg_ex, fdlg_ex.folder);
    uint32_t r;

    lfb_fill(x, y, (uint32_t)CHROME_FDLG_W, (uint32_t)CHROME_FDLG_H, WIN98_FACE);
    lfb_title_band(x + 1u, y + 1u, (uint32_t)CHROME_FDLG_W - 2u, (uint32_t)CHROME_H - 2u);
    if (fdlg_mode == GUI_FDLG_SAVE)
        ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, "Save As", 7u, WIN98_TITLE_FG, 1);
    else
        ink_text((uint32_t *)lfb, FB_WIDTH, x + 6u, y + 4u, "Open", 4u, WIN98_TITLE_FG, 1);

    /* Folder list: sunken white box, one 20px row per live child. */
    lfb_fill(lx, ly, lw, lh, WIN98_CLIENT_BG);
    lfb_bevel(lx, ly, lw, lh, 0);
    for (r = 0; r < count && r < (uint32_t)CHROME_FDLG_ROWS; r++) /* bound: FDLG_ROWS */
    {
        uint32_t id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, r);
        uint32_t ry = ly + r * CHROME_FDLG_ROW_H;
        const char *nm = ex_name(id);
        const char *tp = ex_type_name(id);
        uint32_t tl = 0, ty2 = 0;
        int sel = (int)r == fdlg_sel;
        if (sel)
            lfb_fill(lx + 1u, ry + 1u, lw - 2u, CHROME_FDLG_ROW_H - 2u, WIN98_SELECT);
        while (nm[tl] != '\0' && tl < 24u) /* bound: 24 */
            tl++;
        while (tp[ty2] != '\0' && ty2 < 12u) /* bound: 12 */
            ty2++;
        ink_text((uint32_t *)lfb, FB_WIDTH, lx + 6u, ry + 2u, nm, tl,
                 sel ? WIN98_SELECT_FG : WIN98_TEXT, 0);
        ink_text((uint32_t *)lfb, FB_WIDTH, lx + 240u, ry + 2u, tp, ty2,
                 sel ? WIN98_SELECT_FG : WIN98_TEXT, 0);
    }

    /* Up button + "Name:" label + sunken field with caret. */
    lfb_fill(chrome_fdlg_up_x(), fy, CHROME_FDLG_UP_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
    lfb_bevel(chrome_fdlg_up_x(), fy, CHROME_FDLG_UP_W, (uint32_t)CHROME_RUN_BTN_H, 1);
    ink_text((uint32_t *)lfb, FB_WIDTH, chrome_fdlg_up_x() + 12u, fy + 3u, "Up", 2u, WIN98_TEXT, 0);
    ink_text((uint32_t *)lfb, FB_WIDTH, chrome_fdlg_up_x() + CHROME_FDLG_UP_W + 6u, fy + 3u,
             "Name:", 5u, WIN98_TEXT, 0);
    lfb_fill(chrome_fdlg_field_x(), fy, chrome_fdlg_field_w(), (uint32_t)CHROME_RUN_BTN_H,
             WIN98_CLIENT_BG);
    lfb_bevel(chrome_fdlg_field_x(), fy, chrome_fdlg_field_w(), (uint32_t)CHROME_RUN_BTN_H, 0);
    ink_text((uint32_t *)lfb, FB_WIDTH, chrome_fdlg_field_x() + 4u, fy + 3u, fdlg_name, fdlg_len,
             WIN98_TEXT, 0);
    lfb_fill(chrome_fdlg_field_x() + 4u + ui_text_w(fdlg_name), fy + 3u, 1u,
             (uint32_t)CHROME_RUN_BTN_H - 6u, WIN98_TEXT);

    for (r = 0; r < (uint32_t)CHROME_FDLG_BTN_COUNT; r++) /* bound: 2 */
    {
        uint32_t bx = chrome_fdlg_btn_x(r);
        const char *label = (r == (uint32_t)CHROME_FDLG_BTN_ACCEPT)
                                ? (fdlg_mode == GUI_FDLG_SAVE ? "Save" : "Open")
                                : "Cancel";
        uint32_t lw2 = ui_text_w(label);
        lfb_fill(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, WIN98_FACE);
        lfb_bevel(bx, by, (uint32_t)CHROME_RUN_BTN_W, (uint32_t)CHROME_RUN_BTN_H, 1);
        ink_text((uint32_t *)lfb, FB_WIDTH, bx + ((uint32_t)CHROME_RUN_BTN_W - lw2) / 2u,
                 by + chrome_text_y((uint32_t)CHROME_RUN_BTN_H, (uint32_t)FONT_H), label, 6u,
                 WIN98_TEXT, 0);
    }
    lfb_bevel(x, y, (uint32_t)CHROME_FDLG_W, (uint32_t)CHROME_FDLG_H, 1);
}

static int fdlg_press(uint32_t px, uint32_t py)
{
    int b = chrome_fdlg_btn_hit(px, py);
    if (b == CHROME_FDLG_BTN_ACCEPT)
    {
        fdlg_try_accept();
        return 1;
    }
    if (b == CHROME_FDLG_BTN_CANCEL)
    {
        fdlg_close(GUI_FDLG_CANCEL);
        return 1;
    }
    if (chrome_fdlg_up_hit(px, py))
    {
        if (ex_can_up(&fdlg_ex))
        {
            ex_up(&fdlg_ex);
            fdlg_sel = -1;
            frame_dirty = 1;
        }
        return 1;
    }
    {
        int r = chrome_fdlg_row_at(py, ex_child_count(&fdlg_ex, fdlg_ex.folder));
        if (r >= 0)
        {
            uint32_t id = ex_child_nth(&fdlg_ex, fdlg_ex.folder, (uint32_t)r);
            if (ex_is_folder(id))
            {
                ex_goto(&fdlg_ex, id);
                fdlg_sel = -1;
                fdlg_set_field("");
            }
            else
            {
                fdlg_sel = r;
                fdlg_set_field(ex_name(id));
            }
            frame_dirty = 1;
        }
    }
    return 1; /* modal: presses elsewhere in the dialog are swallowed */
}

static int fdlg_key(uint16_t code, int pressed)
{
    char ch;
    if (!pressed)
        return 1;
    if (code == KEY_ESC)
    {
        fdlg_close(GUI_FDLG_CANCEL);
        return 1;
    }
    if (code == KEY_ENTER || code == 96u /* KEY_KPENTER */)
    {
        fdlg_try_accept();
        return 1;
    }
    if (code == KEY_BACKSPACE)
    {
        if (fdlg_len > 0u)
            fdlg_name[--fdlg_len] = '\0';
        frame_dirty = 1;
        return 1;
    }
    if (code == KEY_UP || code == KEY_DOWN)
    {
        uint32_t count = ex_child_count(&fdlg_ex, fdlg_ex.folder);
        if (count > 0u)
        {
            int sel = fdlg_sel;
            if (code == KEY_DOWN)
                sel = sel < 0 ? 0 : (sel + 1 < (int)count ? sel + 1 : (int)count - 1);
            else
                sel = sel < 0 ? (int)count - 1 : (sel > 0 ? sel - 1 : 0);
            fdlg_sel = sel;
            fdlg_set_field(ex_name(ex_child_nth(&fdlg_ex, fdlg_ex.folder, (uint32_t)sel)));
            frame_dirty = 1;
        }
        return 1;
    }
    if (kbd_mods.ctrl)
        return 1;
    ch = keycode_to_ascii(code, &kbd_mods);
    if (ch < ' ' || ch >= 0x7F || fdlg_len >= (uint32_t)CHROME_FDLG_NAME_MAX)
        return 1;
    fdlg_name[fdlg_len++] = ch;
    fdlg_name[fdlg_len] = '\0';
    frame_dirty = 1;
    return 1;
}

static const chrome_win_t chrome_wins[] = {
    {"run", run_is_open, lfb_run_dialog, run_press, run_key_wrap, 0},
    {"message", mbox_is_open, lfb_mbox, mbox_press, mbox_key, 1},
    {"filedlg", fdlg_is_open, lfb_fdlg, fdlg_press, fdlg_key, 1},
};
#define CHROME_WIN_N (sizeof(chrome_wins) / sizeof(chrome_wins[0]))

#endif /* GUI_HW_MODALS_H */
