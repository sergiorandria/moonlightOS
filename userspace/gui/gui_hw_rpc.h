/*
 * gui_hw_rpc.h - render RPC decode, surfaces, replies and app registry.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_RPC_H
#define GUI_HW_RPC_H

/* Blocking 4-word RECV on our own endpoint (GUI_TID). Call only when
 * the level-triggered queued bit (0x10) is set: this thread is the
 * sole consumer, so exactly one blocking RECV is race-free. */
static long gui_render_recv(uint64_t *w, unsigned long *sender)
{
    return u_recv((unsigned long)GUI_TID, w, 4u, sender, NULL, NULL);
}

static uint32_t gui_rw(const uint64_t *m, unsigned o)
{
    const uint8_t *b = (const uint8_t *)m;
    return (uint32_t)b[o] | ((uint32_t)b[o + 1] << 8) | ((uint32_t)b[o + 2] << 16) | ((uint32_t)b[o + 3] << 24);
}

/* A whole 64-bit message word. Payloads that carry eight bytes of text (the
 * menu label halves and the message-box chunks) must not be narrowed to 32
 * bits: the second half of every four-byte run would vanish. */
static uint64_t gui_rq(const uint64_t *m, unsigned o)
{
    const uint8_t *b = (const uint8_t *)m;
    uint64_t v = 0;
    unsigned i;
    for (i = 0; i < 8u; i++) /* bound: 8 */
        v |= (uint64_t)b[o + i] << (8u * i);
    return v;
}

/* VGA 16-color palette for PUTS indices. Authority: console.h
 * vga_palette — keep in sync (mismatch paints wrong colors, not garble).
 * PUTC carries raw RGB and never touches this table. */
static const uint32_t gui_palette[16] = {
    0xFF000000, /* 0: Black */
    0xFFAA0000, /* 1: Red */
    0xFF00AA00, /* 2: Green */
    0xFFAAAA00, /* 3: Yellow */
    0xFF0000AA, /* 4: Blue */
    0xFFAA00AA, /* 5: Magenta */
    0xFF00AAAA, /* 6: Cyan */
    0xFFAAAAAA, /* 7: White */
    0xFF555555, /* 8: Bright Black (Gray) */
    0xFFFF5555, /* 9: Bright Red */
    0xFF55FF55, /* 10: Bright Green */
    0xFFFFFF55, /* 11: Bright Yellow */
    0xFF5555FF, /* 12: Bright Blue */
    0xFFFF55FF, /* 13: Bright Magenta */
    0xFF55FFFF, /* 14: Bright Cyan */
    0xFFFFFFFF, /* 15: Bright White */
};

/* ---- window client surfaces (S4d) ------------------------------------- *
 * Every client surface lives in the compositor arena (surf.h) and is
 * stride = its own width; callers validate the rectangle against the
 * window's real client size first, so these loops stay unchecked. */
static void surf_fill_rect(uint32_t sid, uint32_t x, uint32_t y,
                           uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t *base = surf_base(sid);
    uint32_t v = 0xFF000000u | (rgb & 0x00FFFFFFu);
    uint32_t st = surf_stride(sid);
    uint32_t r, c;
    if (!base || st == 0u)
        return;
    for (r = 0; r < h; r++) /* bound: SURF_MAX_H */
        for (c = 0; c < w; c++) /* bound: SURF_MAX_W */
            base[(y + r) * st + (x + c)] = v;
}

/* Proportional run into a surface: clear the run's box to bg, then ink each
 * glyph within its own span. Precondition (callers clip first): the run's
 * width fits the client area. */
static void surf_text_run(uint32_t sid, uint32_t x, uint32_t y, const char *chars,
                          uint32_t len, uint32_t fg, uint32_t bg)
{
    uint32_t *base = surf_base(sid);
    uint32_t i, cx = x;
    surf_fill_rect(sid, x, y, ui_text_n_w(chars, len), (uint32_t)FONT_H, bg);
    for (i = 0; i < len; i++) /* bound: 4 */
    {
        uint32_t adv = ui_adv(chars[i]);
        glyph_span(base, surf_stride(sid), cx, y, chars[i], adv, fg, 0);
        cx += adv;
    }
}

/* Same run, but every glyph is inked over whatever is already there. A
 * client paints the cell (button face, display field) with an exact colour
 * first, which is the only way to get black-on-0xC0C0C0: the 16-colour
 * palette has no index for the 98 face. */
static void surf_text_run_rgb(uint32_t sid, uint32_t x, uint32_t y, const char *chars,
                              uint32_t len, uint32_t fg)
{
    uint32_t *base = surf_base(sid);
    uint32_t i, cx = x;
    for (i = 0; i < len; i++) /* bound: 4 */
    {
        uint32_t adv = ui_adv(chars[i]);
        glyph_span(base, surf_stride(sid), cx, y, chars[i], adv, fg, 0);
        cx += adv;
    }
}

/* Client calls get exactly one status word back on the sender's endpoint;
 * console render tags never wait for a reply. */
static void gui_reply(unsigned long sender, long status)
{
    u_reply(sender, status);
}

/* Current WM_RECT colour, per window: a client sets it once instead of
 * packing 4-bit channels into every call. The default matches the neutral
 * client fill WM_CREATE paints. */
static uint32_t wm_paint_color[WM_N];

/* Server -> client push. ASEND never blocks: a busy app loses an event
 * instead of stalling the desktop, and the kernel drops it cleanly when the
 * slot is dead. */
static void gui_send_event(unsigned long tid, uint32_t tag, uint32_t a,
                           uint32_t b, uint32_t c)
{
    uint64_t ev[4];
    ev[0] = (uint64_t)tag;
    ev[1] = (uint64_t)a;
    ev[2] = (uint64_t)b;
    ev[3] = (uint64_t)c;
    (void)u_asend(tid, ev, 4u);
}

/* A window owned by another compartment is painted through the RPC path;
 * the display server paints its own windows directly. */
static int gui_is_client(uint32_t id)
{
    int owner = wm_owner(id);
    return owner != (int)WM_OWNER_SERVER && owner != (int)WM_OWNER_NONE;
}

/* ---- App registry ------------------------------------------------------ *
 * An application is a standalone ELF spawned on demand into an app
 * compartment (tid 11..19). The server keeps the launch entry point and the
 * compartment/window it ended up with; the app owns its client area through
 * the client ABI, so the desktop never contains app logic.
 *
 * `tid` is 0 until a launch succeeds. `win` fills in from the WM_CREATE the
 * app sends (sender is the tid) and clears when that window goes away, so a
 * second launch raises the existing window instead of starting another copy.
 * `fresh` marks the first WM_CREATE after a spawn: that is the only create
 * that may reap the tid's older windows, because an app may own more than
 * one (the Files app opens File System and Trash) and its second create must
 * not take down the first. A compartment cannot outlive its windows in
 * normal use: the only way out is the close event the server sends before
 * destroying them. */
#define APP_WIN_NONE 0xFFFFFFFFu

typedef struct
{
    uint8_t idx;   /* initrd index (tools/mkinitrd.sh + shell_programs.h) */
    uint8_t tid;   /* compartment, 0 = not running */
    uint8_t fresh; /* 1 until the first WM_CREATE after a spawn */
    uint32_t win;  /* APP_WIN_NONE until the app creates a window */
} app_slot_t;

/* One row per app: the launch entry point is the initrd index, and the
 * taskbar/caption name is the title the app sends in WM_TITLE. */
#define APP_CALC 0
#define APP_MINES 1
#define APP_EDITOR 2
#define APP_CHARMAP 3
#define APP_SOL 4
#define APP_PAINT 5
#define APP_FILES 6
#define APP_BROWSER 7
static app_slot_t app_slots[] = {
    {12, 0, 0, APP_WIN_NONE}, /* Calculator (initrd 12) */
    {13, 0, 0, APP_WIN_NONE}, /* Minesweeper (initrd 13) */
    {14, 0, 0, APP_WIN_NONE}, /* Text Editor (initrd 14) */
    {15, 0, 0, APP_WIN_NONE}, /* Character Map (initrd 15) */
    {16, 0, 0, APP_WIN_NONE}, /* Solitaire (initrd 16) */
    {17, 0, 0, APP_WIN_NONE}, /* Paint (initrd 17) */
    {18, 0, 0, APP_WIN_NONE}, /* Files: File System + Trash (initrd 18) */
    {19, 0, 0, APP_WIN_NONE}, /* Browser (initrd 19) */
};
#define APP_N ((int)(sizeof(app_slots) / sizeof(app_slots[0])))

static app_slot_t *app_by_tid(unsigned long tid)
{
    int i;
    for (i = 0; i < APP_N; i++) /* bound: APP_N */
        if (app_slots[i].tid != 0 && (unsigned long)app_slots[i].tid == tid)
            return &app_slots[i];
    return 0;
}

/* Forget a window that went away. `owner` is the tid captured before the
 * destroy, because after it the window record is gone. The row keeps a
 * window id only while the tid still owns one: an app with two windows
 * (the Files app) is still running after the first one closes. */
static void app_window_gone(unsigned long owner)
{
    app_slot_t *s = app_by_tid(owner);
    int i;
    if (s == 0)
        return;
    if (s->win != APP_WIN_NONE && wm_owner(s->win) == (int)owner)
        return; /* the representative window survived */
    s->win = APP_WIN_NONE;
    for (i = 0; i < WM_N; i++) /* bound: WM_N */
    {
        if (wm_owner((uint32_t)i) != (int)owner)
            continue;
        s->win = (uint32_t)i;
        return;
    }
    s->win = APP_WIN_NONE;
}

/* Launch (or re-focus) one app. SPAWN hands back a tid that may be a
 * recycled slot whose previous occupant died without closing its window;
 * the new app's WM_CREATE reaps whatever else that tid still owns, so here
 * it is enough to drop a stale registry row. Returns 0 when the app is
 * (already) running. */
static int app_launch(app_slot_t *s)
{
    wm_info_t wi;
    long tid;

    if (s->win != APP_WIN_NONE && wm_get(s->win, &wi) == 0)
    {
        if (wm_minimized(s->win))
        {
            wm_restore(s->win);
            gui_send_event((unsigned long)wm_owner(s->win), GUI_EV_PAINT, s->win, 0u, 0u);
        }
        else
            wm_raise(s->win);
        (void)wm_set_focus((int)s->win);
        frame_dirty = 1;
        return 0;
    }
    s->win = APP_WIN_NONE;
    tid = u_invoke(V2_INV_SPAWN, (long)s->idx, 0, 0);
    if (tid <= 0)
        return -1;
    /* One compartment belongs to one app: clear a stale row that still
     * claims the tid SPAWN just handed out, or its WM_CREATE would be
     * attributed to the old app. Its window is reaped by that WM_CREATE
     * (wm_destroy_owned_except), not here - see compositor.h. */
    {
        int i;
        for (i = 0; i < APP_N; i++) /* bound: APP_N */
            if (&app_slots[i] != s && (unsigned long)app_slots[i].tid == (unsigned long)tid)
                app_slots[i].tid = 0;
    }
    s->tid = (uint8_t)tid;
    /* The next create is this app's first: it may reap the slot's older
     * windows. A later create must not, or a two-window app would destroy
     * its own first window. */
    s->fresh = 1;
    frame_dirty = 1;
    return 0;
}

/* Desktop-initiated close (Alt+F4, caption Close): tell the owner while the
 * window still exists, then take it down. The app owns its lifetime and
 * exits after the event; a dead owner simply never sees it. */
static void gui_close_window(uint32_t id)
{
    int owner = wm_owner(id);
    if (gui_is_client(id))
        gui_send_event((unsigned long)owner, GUI_EV_CLOSE, id, 0u, 0u);
    wm_destroy(id);
    gui_surfaces_gc();
    app_window_gone((unsigned long)owner);
    frame_dirty = 1;
}

#endif /* GUI_HW_RPC_H */
