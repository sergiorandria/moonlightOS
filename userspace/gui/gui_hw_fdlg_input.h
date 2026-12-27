/*
 * gui_hw_fdlg_input.h - common file dialog press and key handlers.
 *
 * Verbatim split from gui_hw_modals.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_FDLG_INPUT_H
#define GUI_HW_FDLG_INPUT_H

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

#endif /* GUI_HW_FDLG_INPUT_H */
