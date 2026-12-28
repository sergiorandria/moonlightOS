/*
 * app_window.h - window creation, selection, title, raise and resize helpers.
 *
 * Verbatim split from app.h; included only by app.h in each app
 * single-TU build. Not standalone: shares app_t, protocol constants
 * and helpers defined by app.h and earlier unity headers.
 */
#ifndef APP_WINDOW_H
#define APP_WINDOW_H

/* ---- window ------------------------------------------------------------ */

/* Retitle the window the paint calls address. The server stores whole
 * 4-byte words, so the title is sent in batches of up to four bytes. */
static inline void app_title(app_t *a, const char *title)
{
    uint32_t off = 0;
    while (title[off] != '\0') /* bound: APP_TITLE bytes */
    {
        uint64_t m[4];
        uint64_t chars = 0;
        uint32_t i;
        for (i = 0; i < 4u && title[off + i] != '\0'; i++) /* bound: 4 */
            chars |= (uint64_t)(uint8_t)title[off + i] << (8u * i);
        m[0] = GUI_RPC_W0(GUI_RPC_WM_TITLE, a->win);
        m[1] = off;
        m[2] = chars;
        m[3] = 0;
        (void)app_call(a, m);
        off += i;
    }
}

/* Bring the selected window to the top and give it the keyboard. The server
 * treats WM_RAISE as a click on the title bar for focus purposes. */
static inline void app_raise(app_t *a)
{
    uint64_t m[4];
    if (a->win == APP_NO_WIN)
        return;
    m[0] = GUI_RPC_W0(GUI_RPC_WM_RAISE, a->win);
    m[1] = m[2] = m[3] = 0;
    (void)app_call(a, m);
}

/* Register the compartment: the app's own tid (its RECV endpoint), an empty
 * event queue and no windows. app_open() does this and then creates one. */
static inline int app_connect(app_t *a)
{
    a->win = APP_NO_WIN;
    a->cw = 0u;
    a->ch = 0u;
    a->npen = 0u;
    a->qn = 0u;
    a->nwin = 0u;
    a->head = 0u;
    a->closed = 0u;
    a->tid = (unsigned long)APP_SELF();
    return (long)a->tid <= 0 ? -1 : 0;
}

/* A window the app owns, by id, or NULL. Paint calls read a->win/a->cw/ch,
 * so an app with two windows selects the one it is painting. */
static inline app_win_t *app_win_of(app_t *a, uint32_t id)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)a->nwin; i++) /* bound: APP_WINS */
        if (a->wins[i].id == id)
            return &a->wins[i];
    return 0;
}

/* Point the paint calls at `id`. 0 when the app does not own that window. */
static inline int app_select(app_t *a, uint32_t id)
{
    app_win_t *w = app_win_of(a, id);
    if (w == 0)
        return 0;
    a->win = w->id;
    a->cw = w->cw;
    a->ch = w->ch;
    return 1;
}

/* Forget a window the server closed. Its id stays in the slot and becomes
 * APP_NO_WIN, so a role that maps to a slot index keeps its index. */
static inline void app_drop(app_t *a, uint32_t id)
{
    app_win_t *w = app_win_of(a, id);
    if (w != 0)
        w->id = APP_NO_WIN;
    if (a->win == id)
    {
        a->win = APP_NO_WIN;
        a->cw = 0u;
        a->ch = 0u;
    }
    a->closed = 1u;
}

/* Apply a GUI_EV_SIZE event: the server granted the window a new client
 * size. Returns 1 when the recorded size actually changed, 0 for a window
 * this app does not own or a malformed event. The selected window's
 * a->cw/ch follow, because every paint primitive clips against them. */
static inline int app_resize_window(app_t *a, const app_event_t *e)
{
    uint32_t id = (uint32_t)e->w[1];
    uint32_t cw = (uint32_t)(e->w[2] >> 16);
    uint32_t ch = (uint32_t)(e->w[2] & 0xFFFFu);
    app_win_t *w = app_win_of(a, id);
    if (w == 0 || cw == 0u || ch == 0u)
        return 0;
    if (w->cw == cw && w->ch == ch)
        return 0;
    w->cw = cw;
    w->ch = ch;
    if (a->win == id)
    {
        a->cw = cw;
        a->ch = ch;
    }
    return 1;
}

/* Open windows the app still owns; 0 means it may exit. */
static inline int app_live(const app_t *a)
{
    uint32_t i, n = 0;
    for (i = 0; i < (uint32_t)a->nwin; i++) /* bound: APP_WINS */
        if (a->wins[i].id != APP_NO_WIN)
            n++;
    return (int)n;
}

/* Create one window at a fixed outer position and title it. The server picks
 * the id when `id` is GUI_WM_ANY_ID and replies with it, so an app never
 * depends on a slot number another app may already own. `menubar` is 1 when
 * the window declares a menu band: the band is non-client, so the outer
 * height grows by CHROME_MENUBAR_H while the client stays `cw`x`ch`. */
static inline int app_create_full(app_t *a, uint32_t id, uint32_t x, uint32_t y, uint32_t cw,
                                  uint32_t ch, const char *title, int menubar)
{
    uint64_t m[4];
    long got;
    uint32_t ow = cw + 2u * (uint32_t)CHROME_BORDER;
    uint32_t oh = ch + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER +
                  (menubar ? (uint32_t)CHROME_MENUBAR_H : 0u);
    uint32_t slot = (uint32_t)a->nwin;
    uint32_t i;

    /* Reuse the slot of a window the server closed: a role that is reopened
     * must not run out of APP_WINS entries over the app's lifetime. */
    for (i = 0; i < (uint32_t)a->nwin; i++) /* bound: APP_WINS */
        if (a->wins[i].id == APP_NO_WIN)
        {
            slot = i;
            break;
        }
    if (slot == (uint32_t)a->nwin)
    {
        if (a->nwin >= (uint8_t)APP_WINS)
            return -1;
        a->nwin++;
    }
    m[0] = GUI_RPC_W0(GUI_RPC_WM_CREATE, id);
    m[1] = ((uint64_t)x << 16) | y;
    m[2] = ((uint64_t)ow << 16) | oh;
    m[3] = menubar ? GUI_WM_MENUBAR : 0u;
    got = app_call(a, m);
    if (got < 0 || (uint32_t)got == GUI_WM_ANY_ID)
    {
        if (slot + 1u == (uint32_t)a->nwin)
            a->nwin--;
        return -1;
    }
    a->wins[slot].id = (uint32_t)got;
    a->wins[slot].cw = cw;
    a->wins[slot].ch = ch;
    (void)app_select(a, (uint32_t)got);
    app_title(a, title);
    return 0;
}

/* A window with no menu band (the common case). */
static inline int app_create_at(app_t *a, uint32_t id, uint32_t x, uint32_t y, uint32_t cw,
                                uint32_t ch, const char *title)
{
    return app_create_full(a, id, x, y, cw, ch, title, 0);
}

/* One window centred in the desktop's work area. */
static inline int app_create(app_t *a, uint32_t id, uint32_t cw, uint32_t ch, const char *title)
{
    uint32_t ow = cw + 2u * (uint32_t)CHROME_BORDER;
    uint32_t oh = ch + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER;
    uint32_t x = ow < (uint32_t)GUI_W ? ((uint32_t)GUI_W - ow) / 2u : 0u;
    uint32_t y = oh < (uint32_t)CHROME_WORK_H ? ((uint32_t)CHROME_WORK_H - oh) / 2u : 0u;
    return app_create_at(a, id, x, y, cw, ch, title);
}

/* Centring for a window that carries a menu band above its client. */
static inline int app_create_menu(app_t *a, uint32_t id, uint32_t cw, uint32_t ch,
                                  const char *title)
{
    uint32_t ow = cw + 2u * (uint32_t)CHROME_BORDER;
    uint32_t oh = ch + (uint32_t)CHROME_H + (uint32_t)CHROME_BORDER +
                  (uint32_t)CHROME_MENUBAR_H;
    uint32_t x = ow < (uint32_t)GUI_W ? ((uint32_t)GUI_W - ow) / 2u : 0u;
    uint32_t y = oh < (uint32_t)CHROME_WORK_H ? ((uint32_t)CHROME_WORK_H - oh) / 2u : 0u;
    return app_create_full(a, id, x, y, cw, ch, title, 1);
}

/* One window, centred in the desktop's work area: connect and create. */
static inline int app_open(app_t *a, uint32_t cw, uint32_t ch, const char *title)
{
    if (app_connect(a) != 0)
        return -1;
    return app_create(a, GUI_WM_ANY_ID, cw, ch, title);
}

/* Same, with the menu band the app is about to fill. */
static inline int app_open_menu(app_t *a, uint32_t cw, uint32_t ch, const char *title)
{
    if (app_connect(a) != 0)
        return -1;
    return app_create_menu(a, GUI_WM_ANY_ID, cw, ch, title);
}

#endif /* APP_WINDOW_H */
