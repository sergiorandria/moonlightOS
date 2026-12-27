/*
 * gui_hw_fdlg_state.h - common file dialog state, lifecycle and field helpers.
 *
 * Verbatim split from gui_hw_modals.h; included only by that header.
 * Not standalone: relies on types, globals and static helpers defined
 * above the include site in gui_hw.c.
 */
#ifndef GUI_HW_FDLG_STATE_H
#define GUI_HW_FDLG_STATE_H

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

#endif /* GUI_HW_FDLG_STATE_H */
