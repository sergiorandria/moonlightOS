/*
 * gui_hw_state.h - window reply, menus, message box, clipboard and readback state.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_STATE_H
#define GUI_HW_STATE_H

/* A silent call (GUI_RPC_SILENT) came by ASEND, so there is no reply slot:
 * the client learns ordering from the COMPOSE that ends its batch. */
static void window_reply(unsigned long sender, long status, int silent)
{
    if (!silent)
        gui_reply(sender, status);
}

/* ---- window menus (non-client) ----------------------------------------- *
 * The app names its menu and the server owns the rest: the band under the
 * caption, the popup, the highlight and the command event. One model per
 * window id, so a menu dies with its window and no allocation is needed. */
static menu_t menus[WM_N];
/* The open popup: window, bar and highlighted row, or -1 for closed. */
static int open_menu_win = -1;
static int open_menu_bar = -1;
static int open_menu_item = -1;

/* Input helpers defined with the mouse routing; declared here because the
 * pointer-motion path (earlier in the file) tracks the popup highlight. */
static void menu_popup_close(void);
static void menu_popup_open(int win, int bar);
static int gui_menu_click(uint32_t px, uint32_t py);
static void gui_menu_hover(uint32_t px, uint32_t py);

/* Client size/origin of a window that may carry a menu band. */
static inline uint32_t win_client_y(const wm_info_t *wi)
{
    return wm_client_y_menu(wi->y, wi->menubar);
}

static inline uint32_t win_client_h(const wm_info_t *wi)
{
    return wm_client_h_menu(wi->h, wi->menubar);
}

/* ---- message box (server-owned modal) ---------------------------------- *
 * Chunks arrive one WM_MSG at a time; the last one opens the box and the app
 * keeps running until GUI_EV_MBOX answers it. Only one box exists, so a
 * second request while it is up is refused instead of queued. */
static int mbox_open;
static int mbox_pending;
static unsigned long mbox_pending_from;
static unsigned long mbox_owner;
static uint32_t mbox_win;
static uint32_t mbox_buttons = 1u; /* 1 = OK, 2 = OK/Cancel */
static uint32_t mbox_len;
static char mbox_text[CHROME_MBOX_TEXT_MAX + 1];

static void mbox_close(uint32_t result)
{
    unsigned long owner = mbox_owner;
    uint32_t win = mbox_win;

    if (!mbox_open)
        return;
    mbox_open = 0;
    mbox_len = 0u;
    mbox_text[0] = '\0';
    mbox_owner = 0;
    frame_dirty = 1;
    if (owner != 0u)
        gui_send_event(owner, GUI_EV_MBOX, win, result, 0u);
}

/* Append up to 16 wire bytes, then open on the final chunk. The text is
 * capped at CHROME_MBOX_TEXT_MAX and stays terminated; a box that overflows
 * shows the start of the message, never a jagged tail. */
static void mbox_chunk(uint32_t id, uint32_t flags, uint64_t lo, uint64_t hi,
                       unsigned long sender, int silent)
{
    uint32_t i;

    if (mbox_open)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    if (!mbox_pending || mbox_pending_from != sender)
    {
        mbox_pending = 1;
        mbox_pending_from = sender;
        mbox_len = 0u;
        mbox_text[0] = '\0';
        mbox_buttons = (flags & GUI_MSG_QUESTION) ? 2u : 1u;
    }
    else if ((flags & GUI_MSG_QUESTION) != 0u)
    {
        mbox_buttons = 2u;
    }
    for (i = 0; i < 16u; i++) /* bound: 16 wire bytes */
    {
        uint64_t w = (i < 8u) ? lo : hi;
        char c = (char)((w >> (8u * (i & 7u))) & 0xFFu);
        if (c == '\0')
            break;
        if (mbox_len < (uint32_t)CHROME_MBOX_TEXT_MAX)
            mbox_text[mbox_len++] = c;
    }
    mbox_text[mbox_len] = '\0';

    if ((flags & GUI_MSG_MORE) != 0u)
    {
        window_reply(sender, GUI_R_OK, silent);
        return;
    }
    mbox_pending = 0;
    mbox_win = id;
    mbox_owner = sender;
    mbox_open = 1;
    frame_dirty = 1;
    window_reply(sender, GUI_R_OK, silent);
}

/* Drop a menu that belonged to a window that is going away (destroy, or a
 * create reaping an older window). */
static void menu_forget(uint32_t id)
{
    if (id >= (uint32_t)WM_N)
        return;
    menu_init(&menus[id]);
    if (open_menu_win == (int)id)
    {
        open_menu_win = -1;
        open_menu_bar = -1;
        open_menu_item = -1;
    }
}

/* ---- the text clipboard ------------------------------------------------- *
 * One string in the display server, window-agnostic: any window owner may
 * set or get it (the gui_window_rpc ownership check has already passed by
 * the time these run). SET arrives in 16-byte chunks like the message box
 * text (GUI_CLIP_MORE while more follow; the last chunk commits and
 * broadcasts GUI_EV_CLIPBOARD to every client owner). GET answers one
 * 6-byte piece per call with the total length in the reply's top 16 bits,
 * so the caller loops on offset until it holds the whole string. The live
 * buffer is what the console paste (Ctrl+V with no client focused) types. */
static char clip_buf[GUI_CLIP_MAX + 1];
static uint32_t clip_len;
static int clip_pending;
static unsigned long clip_from;
static char clip_stage[GUI_CLIP_MAX + 1];
static uint32_t clip_stage_len;

static void clip_chunk(uint32_t flags, uint64_t lo, uint64_t hi,
                       unsigned long sender, int silent)
{
    uint32_t i;

    if (!clip_pending || clip_from != sender)
    {
        clip_pending = 1;
        clip_from = sender;
        clip_stage_len = 0u;
        clip_stage[0] = '\0';
    }
    for (i = 0; i < 16u; i++) /* bound: 16 wire bytes */
    {
        uint64_t w = (i < 8u) ? lo : hi;
        char c = (char)((w >> (8u * (i & 7u))) & 0xFFu);
        if (c == '\0')
            break;
        if (clip_stage_len < (uint32_t)GUI_CLIP_MAX)
            clip_stage[clip_stage_len++] = c;
    }
    clip_stage[clip_stage_len] = '\0';

    if ((flags & GUI_CLIP_MORE) != 0u)
    {
        window_reply(sender, GUI_R_OK, silent);
        return;
    }
    clip_pending = 0;
    clip_len = clip_stage_len;
    for (i = 0; i <= clip_len; i++) /* bound: GUI_CLIP_MAX+1 */
        clip_buf[i] = clip_stage[i];
    /* Every client owner hears about the change (a full queue drops the
     * notice for that app, which is fine: the text itself is the state). */
    {
        uint32_t id;
        for (id = 0; id < (uint32_t)WM_N; id++) /* bound: WM_N */
            if (gui_is_client(id))
                gui_send_event((unsigned long)wm_owner(id), GUI_EV_CLIPBOARD, 0u, 0u, 0u);
    }
    window_reply(sender, GUI_R_OK, silent);
}

static void clip_get(uint32_t off, unsigned long sender, int silent)
{
    uint64_t v = (uint64_t)clip_len << 48;
    uint32_t i;

    if (off > clip_len)
        off = clip_len;
    for (i = 0; i < 6u && off + i < clip_len; i++) /* bound: 6 */
        v |= (uint64_t)(uint8_t)clip_buf[off + i] << (8u * i);
    window_reply(sender, (long)v, silent);
}

/* ---- file readback (path in, captured bytes out) ------------------------ *
 * The path arrives in CLIP-shaped chunks; the commit types
 * `cat -x <path>` at the console prompt through the ordinary key path and
 * arms the capture (state above, at the console painters). One capture at
 * a time: a second commit while one runs is refused. The typed command
 * scrolls through the user's terminal like any shell command typed for
 * them — visible, and the price of having no read service. */
static char frd_path[64];
static uint32_t frd_path_len;
static int frd_path_pending;
static unsigned long frd_path_from;

static void frd_begin(const char *path, uint32_t win, unsigned long sender)
{
    uint32_t i;
    static const char pre[] = "cat -x ";
    frd_active = 1;
    frd_hist_rows = 0u;
    frd_ticks = 0u;
    frd_len = 0u;
    frd_win = win;
    frd_owner = sender;
    for (i = 0; pre[i] != '\0'; i++) /* bound: 7 */
        gui_send_key_event(0, (uint32_t)(uint8_t)pre[i], 0u, 1u);
    for (i = 0; path[i] != '\0'; i++) /* bound: path cap */
        gui_send_key_event(0, (uint32_t)(uint8_t)path[i], 0u, 1u);
    gui_send_key_event(0, (uint32_t)'\n', 0u, 1u);
}

static void frd_chunk(uint32_t flags, uint64_t lo, uint64_t hi,
                      uint32_t win, unsigned long sender, int silent)
{
    uint32_t i;

    if (frd_active)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    if (!frd_path_pending || frd_path_from != sender)
    {
        frd_path_pending = 1;
        frd_path_from = sender;
        frd_path_len = 0u;
        frd_path[0] = '\0';
    }
    for (i = 0; i < 16u; i++) /* bound: 16 wire bytes */
    {
        uint64_t w = (i < 8u) ? lo : hi;
        char c = (char)((w >> (8u * (i & 7u))) & 0xFFu);
        if (c == '\0')
            break;
        if (frd_path_len < (uint32_t)sizeof(frd_path) - 1u)
            frd_path[frd_path_len++] = c;
    }
    frd_path[frd_path_len] = '\0';

    if ((flags & GUI_CLIP_MORE) != 0u)
    {
        window_reply(sender, GUI_R_OK, silent);
        return;
    }
    frd_path_pending = 0;
    if (frd_path_len == 0u)
    {
        window_reply(sender, GUI_R_DENY, silent);
        return;
    }
    frd_begin(frd_path, win, sender);
    window_reply(sender, GUI_R_OK, silent);
}

static void frd_get(uint32_t off, unsigned long sender, int silent)
{
    uint64_t v = (uint64_t)frd_len << 48;
    uint32_t i;

    if (off > frd_len)
        off = frd_len;
    for (i = 0; i < 6u && off + i < frd_len; i++) /* bound: 6 */
        v |= (uint64_t)frd_buf[off + i] << (8u * i);
    window_reply(sender, (long)v, silent);
}

/* The common file dialog (defined with the other chrome modals below, ahead
 * of the registry table): the RPC points here. */
static int chrome_win_modal_open(void);
static void fdlg_begin(uint32_t mode, uint32_t win, unsigned long sender);
static void fdlg_get(uint32_t off, unsigned long sender, int silent);
static void fdlg_cancel_for(uint32_t win);

/* Tell a window's owner the client size it actually has. The app applies it
 * on receipt, so it can relayout; an event dropped by a slow app is re-sent
 * when the resize gesture ends. The console has no owner app to notify. */
static void gui_resize_notify(uint32_t id)
{
    wm_info_t wi;
    if (id == WM_CONSOLE_ID || wm_get(id, &wi) != 0)
        return;
    gui_send_event((unsigned long)wm_owner(id), GUI_EV_SIZE, id,
                   (wm_client_w(wi.w) << 16) | win_client_h(&wi), 0u);
}

#endif /* GUI_HW_STATE_H */
