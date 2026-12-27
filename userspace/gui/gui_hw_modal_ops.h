/*
 * gui_hw_modal_ops.h - message box and Run dialog modal descriptors.
 *
 * Verbatim split from gui_hw_modals.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_MODAL_OPS_H
#define GUI_HW_MODAL_OPS_H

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

#endif /* GUI_HW_MODAL_OPS_H */
