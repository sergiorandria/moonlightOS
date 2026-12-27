/*
 * gui_hw_modal_registry.h - chrome modal descriptor table.
 *
 * Verbatim split from gui_hw_modals.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_MODAL_REGISTRY_H
#define GUI_HW_MODAL_REGISTRY_H

static const chrome_win_t chrome_wins[] = {
    {"run", run_is_open, lfb_run_dialog, run_press, run_key_wrap, 0},
    {"message", mbox_is_open, lfb_mbox, mbox_press, mbox_key, 1},
    {"filedlg", fdlg_is_open, lfb_fdlg, fdlg_press, fdlg_key, 1},
};
#define CHROME_WIN_N (sizeof(chrome_wins) / sizeof(chrome_wins[0]))

#endif /* GUI_HW_MODAL_REGISTRY_H */
