/* apps/lib/app.h - the client side of the display-server window ABI.
 *
 * An app is a standalone ELF spawned into an app compartment (tid 11..19).
 * It owns a window by asking the display server for one, paints its client
 * area through the RPC tags in gui/display.h, and receives input as events on
 * its own endpoint. All of the window management - caption, frame, close and
 * minimize buttons, z-order, taskbar - stays in the server, so an app is a
 * client area plus a model.
 *
 * Painting is batched. Paint calls go out with ASEND (never block) and the
 * GUI_RPC_SILENT flag, so the server applies them without a reply and holds
 * the composite; app_sync() sends the blocking COMPOSE that ends the batch.
 * IPC preserves per-sender order, so the COMPOSE is the barrier: when its
 * reply arrives every earlier paint is already in the surface.
 *
 * Header-only and stdint-only: the app build has no libc. The font and the
 * advance table are the server's own (gui/font_ui.h, gui/text.h), so a client
 * positions runs exactly where the server inks them.
 */
#ifndef APP_H
#define APP_H

#include <stdint.h>

#include "gui/chrome.h"
#include "gui/display.h"
#include "gui/font_ui.h"
#include "gui/menu.h"
#include "gui/text.h"
#include "services/ipc_protocol.h"
#include "services/v2_uabi.h"

/* The display server's endpoint (kernel/services.h T_GUI, initrd 10). */
#define APP_GUI_TID 10u
/* A repaint is split into batches of this many silent calls, which keeps the
 * server's 32-slot endpoint queue from overflowing while it drains. */
#define APP_BATCH 8u
/* Events buffered while a call waits for its reply. Input is advisory: a
 * full queue drops the newest event rather than blocking the app. */
#define APP_EVQ 16u
/* Windows one compartment can own. One is the common case (a single window
 * app); the Files app is the reason for two - File System and Trash are one
 * model, so they are one compartment, not two that would need a service to
 * share the delete bits. */
#define APP_WINS 2u

typedef struct
{
    uint64_t w[4];
} app_event_t;

/* One window: the id the server allocated and the client size it paints. */
typedef struct
{
    uint32_t id; /* APP_NO_WIN when the server closed it */
    uint32_t cw, ch;
} app_win_t;

typedef struct
{
    unsigned long tid; /* own tid, from V2_INV_SELF: the RECV endpoint */
    uint32_t win;      /* window the paint calls address, or APP_NO_WIN */
    uint32_t cw, ch;   /* client size of that window */
    uint8_t closed;    /* the server closed a window of this app */
    uint8_t npen;      /* silent calls since the last barrier */
    uint8_t nwin;      /* windows registered (ids stay in their slot) */
    uint8_t head;      /* event ring */
    uint8_t qn;
    app_win_t wins[APP_WINS];
    app_event_t q[APP_EVQ];
} app_t;

#define APP_NO_WIN 0xFFFFFFFFu
#define APP_ERR (-1L)

/* The IPC transport, named once so a host test can drive the batching state
 * machine against a fake server (tests/test_app_batch.c). The target build
 * uses the real ecalls; only the host test defines these. */
#ifndef APP_SEND
#define APP_SEND u_send
#endif
#ifndef APP_ASEND
#define APP_ASEND u_asend
#endif
#ifndef APP_RECV
#define APP_RECV u_recv
#endif
#ifndef APP_SELF
#define APP_SELF u_self
#endif

/* ---- plumbing ---------------------------------------------------------- */

static inline void app_queue(app_t *a, const uint64_t *in)
{
    uint32_t slot;
    if (a->qn >= (uint8_t)APP_EVQ)
        return; /* drop the newest: the app was too slow, not the server */
    slot = (uint32_t)(a->head + a->qn) % APP_EVQ;
    a->q[slot].w[0] = in[0];
    a->q[slot].w[1] = in[1];
    a->q[slot].w[2] = in[2];
    a->q[slot].w[3] = in[3];
    a->qn++;
}

static inline int app_is_event(const uint64_t *w, long nwords)
{
    return nwords > 1 && (uint32_t)w[0] >= GUI_EV_MOUSE_DOWN;
}

/* One blocking request/reply call. Events that arrive while waiting are
 * queued, so app_poll() still sees input that landed between paints. */
static inline long app_call(app_t *a, const uint64_t *m)
{
    uint64_t in[4];
    unsigned long sender = 0;

    if (APP_SEND(APP_GUI_TID, m, 4u) < 0)
        return APP_ERR;
    for (;;) /* bound: one reply; events are queued and the loop continues */
    {
        long rc = APP_RECV(a->tid, in, 4u, &sender, 0, 0);
        if (rc <= 0)
            return APP_ERR;
        if (sender != APP_GUI_TID)
            continue;
        if (app_is_event(in, rc))
        {
            app_queue(a, in);
            continue;
        }
        return (long)in[0];
    }
}

/* Drain the paints sent so far WITHOUT presenting them. The reply orders
 * every earlier fill, so the ASEND queue can be refilled, while the frame
 * stays deferred: a full repaint is one presented frame at app_sync, not
 * one per APP_BATCH calls (which is what made a repaint flicker). */
static inline void app_drain(app_t *a)
{
    uint64_t m[4];
    m[0] = GUI_RPC_W0(GUI_RPC_DRAIN, 0);
    m[1] = m[2] = m[3] = 0;
    (void)app_call(a, m);
    a->npen = 0;
}

/* A paint call with no reply. ASEND never blocks; if the server's queue is
 * momentarily full, drain first (a barrier without a present) and retry
 * once. */
static inline void app_paint(app_t *a, uint32_t tag, uint32_t id, uint64_t w1, uint64_t w2, uint64_t w3)
{
    uint64_t m[4];
    m[0] = GUI_RPC_W0(tag | GUI_RPC_SILENT, id);
    m[1] = w1;
    m[2] = w2;
    m[3] = w3;
    if (APP_ASEND(APP_GUI_TID, m, 4u) < 0)
    {
        app_drain(a);
        (void)APP_ASEND(APP_GUI_TID, m, 4u);
    }
    if (++a->npen >= (uint8_t)APP_BATCH)
        app_drain(a);
}

/* End the frame: the COMPOSE reply means every earlier paint is visible.
 * This is the ONE call per repaint that presents, so it must come after all
 * of a window's fills and before waiting for input. */
static inline void app_sync(app_t *a)
{
    uint64_t m[4];
    if (a->npen == 0)
        return;
    m[0] = GUI_RPC_W0(GUI_RPC_COMPOSE, 0);
    m[1] = m[2] = m[3] = 0;
    (void)app_call(a, m);
    a->npen = 0;
}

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

/* ---- menus ------------------------------------------------------------- *
 * One record per call, in the order the app wants them: a bar first, then
 * its items and separators. Indexes are the app's own; the server stores
 * them by index and paints/hit-tests what it was given. */
static inline int app_menu(app_t *a, uint32_t kind, uint32_t bar, uint32_t item,
                           uint32_t cmd, uint32_t flags, const char *label)
{
    uint64_t m[4];
    if (a->win == APP_NO_WIN)
        return -1;
    m[0] = GUI_RPC_W0(GUI_RPC_WM_MENU, a->win);
    m[1] = menu_w1(kind, bar, item, cmd, flags);
    m[2] = menu_label_word(label, 0);
    m[3] = menu_label_word(label, 1);
    return app_call(a, m) < 0 ? -1 : 0;
}

static inline int app_menu_bar(app_t *a, uint32_t bar, const char *label)
{
    return app_menu(a, MENU_KIND_BAR, bar, 0u, 0u, 0u, label);
}

static inline int app_menu_item(app_t *a, uint32_t bar, uint32_t item, uint32_t cmd,
                                uint32_t flags, const char *label)
{
    return app_menu(a, MENU_KIND_ITEM, bar, item, cmd, flags, label);
}

static inline int app_menu_sep(app_t *a, uint32_t bar, uint32_t item)
{
    return app_menu(a, MENU_KIND_SEP, bar, item, 0u, 0u, 0);
}

/* ---- common message box ------------------------------------------------ *
 * The text travels in 16-byte chunks; GUI_MSG_MORE marks every chunk but the
 * last, and the last call opens the server-owned modal. The app keeps
 * running and receives GUI_EV_MBOX with the result. Returns 0 when the box
 * was opened, -1 on a short write. */
static inline int app_message(app_t *a, const char *text, int question)
{
    uint32_t off = 0;
    if (a->win == APP_NO_WIN)
        return -1;
    for (;;) /* bound: CHROME_MBOX_TEXT_MAX bytes */
    {
        uint64_t m[4], lo = 0, hi = 0;
        uint32_t i, n = 0;
        for (i = 0; i < 16u; i++) /* bound: 16 */
        {
            char c = text[off + i];
            if (c == '\0')
                break;
            n++;
            if (i < 8u)
                lo |= (uint64_t)(uint8_t)c << (8u * i);
            else
                hi |= (uint64_t)(uint8_t)c << (8u * (i - 8u));
            if (off + i >= (uint32_t)CHROME_MBOX_TEXT_MAX)
                break;
        }
        m[0] = GUI_RPC_W0(GUI_RPC_WM_MSG, a->win);
        m[1] = (question ? GUI_MSG_QUESTION : 0u) |
               ((uint32_t)(off + n) < (uint32_t)CHROME_MBOX_TEXT_MAX &&
                        text[off + n] != '\0'
                    ? GUI_MSG_MORE
                    : 0u);
        m[2] = lo;
        m[3] = hi;
        if (app_call(a, m) < 0)
            return -1;
        off += n;
        if (text[off] == '\0' || off >= (uint32_t)CHROME_MBOX_TEXT_MAX)
            return 0;
    }
}

/* Put text on the server's clipboard (GUI_RPC_CLIP_SET chunks, the
 * WM_MSG shape). 0 on success, -1 when the app owns no window or a chunk
 * was refused. Text past GUI_CLIP_MAX is truncated by the server. */
static inline int app_clip_set(app_t *a, const char *text)
{
    uint32_t off = 0;
    if (a->win == APP_NO_WIN || !text)
        return -1;
    for (;;) /* bound: GUI_CLIP_MAX bytes */
    {
        uint64_t m[4], lo = 0, hi = 0;
        uint32_t i, n = 0;
        for (i = 0; i < 16u; i++) /* bound: 16 */
        {
            char c = text[off + i];
            if (c == '\0' || off + i >= (uint32_t)GUI_CLIP_MAX)
                break;
            n++;
            if (i < 8u)
                lo |= (uint64_t)(uint8_t)c << (8u * i);
            else
                hi |= (uint64_t)(uint8_t)c << (8u * (i - 8u));
        }
        m[0] = GUI_RPC_W0(GUI_RPC_CLIP_SET, a->win);
        m[1] = ((uint32_t)(off + n) < (uint32_t)GUI_CLIP_MAX && text[off + n] != '\0' &&
                off + n < (uint32_t)GUI_CLIP_MAX)
                   ? GUI_CLIP_MORE
                   : 0u;
        m[2] = lo;
        m[3] = hi;
        if (app_call(a, m) < 0)
            return -1;
        off += n;
        if (text[off] == '\0' || off >= (uint32_t)GUI_CLIP_MAX)
            return 0;
    }
}

/* Fetch the clipboard into buf (NUL-terminated, at most cap-1 bytes).
 * Returns the number of bytes copied, or -1 on transport error. The reply
 * packs the total length in its top 16 bits over 6 bytes of text, so this
 * loops on offset until the copy is whole. */
static inline int app_clip_get(app_t *a, char *buf, uint32_t cap)
{
    uint32_t off = 0, total = 0xFFFFFFFFu;
    if (a->win == APP_NO_WIN || !buf || cap == 0u)
        return -1;
    buf[0] = '\0';
    for (;;) /* bound: GUI_CLIP_MAX/6 calls */
    {
        uint64_t m[4];
        long r;
        uint64_t v;
        uint32_t i, n;
        m[0] = GUI_RPC_W0(GUI_RPC_CLIP_GET, a->win);
        m[1] = off;
        m[2] = m[3] = 0;
        r = app_call(a, m);
        if (r == APP_ERR)
            return -1;
        v = (uint64_t)r;
        total = (uint32_t)(v >> 48);
        if (total > (uint32_t)GUI_CLIP_MAX)
            total = (uint32_t)GUI_CLIP_MAX;
        n = total > off ? total - off : 0u;
        if (n > 6u)
            n = 6u;
        for (i = 0; i < n && off + i + 1u < cap; i++) /* bound: 6 */
            buf[off + i] = (char)((v >> (8u * i)) & 0xFFu);
        off += n;
        if (off >= total || n == 0u)
            break;
    }
    buf[off < cap ? off : cap - 1u] = '\0';
    return (int)(off < cap ? off : cap - 1u);
}

/* Open the server's common file dialog (GUI_FDLG_OPEN/SAVE). The answer
 * arrives later as GUI_EV_FILEDLG; on GUI_FDLG_OK fetch the chosen path
 * with app_file_name(). 0 when the dialog opened, -1 when refused (a
 * modal is already up, or the app owns no window). */
static inline int app_file_dialog(app_t *a, uint32_t mode)
{
    uint64_t m[4];
    if (a->win == APP_NO_WIN)
        return -1;
    m[0] = GUI_RPC_W0(GUI_RPC_FILEDLG, a->win);
    m[1] = mode;
    m[2] = m[3] = 0;
    return app_call(a, m) == GUI_R_OK ? 0 : -1;
}

/* Ask the server to read a file's contents (GUI_RPC_FILE_READ chunks the
 * path; the server types `cat -x` at the prompt and captures the hex —
 * see gui/readback.h). The bytes arrive later as GUI_EV_FILEREAD, then
 * app_file_read_get() fetches them. 0 when the capture started. */
static inline int app_file_read(app_t *a, const char *path)
{
    uint32_t off = 0;
    if (a->win == APP_NO_WIN || !path || path[0] == '\0')
        return -1;
    for (;;) /* bound: path length */
    {
        uint64_t m[4], lo = 0, hi = 0;
        uint32_t i, n = 0;
        for (i = 0; i < 16u; i++) /* bound: 16 */
        {
            char c = path[off + i];
            if (c == '\0')
                break;
            n++;
            if (i < 8u)
                lo |= (uint64_t)(uint8_t)c << (8u * i);
            else
                hi |= (uint64_t)(uint8_t)c << (8u * (i - 8u));
        }
        m[0] = GUI_RPC_W0(GUI_RPC_FILE_READ, a->win);
        m[1] = path[off + n] != '\0' ? GUI_CLIP_MORE : 0u;
        m[2] = lo;
        m[3] = hi;
        if (app_call(a, m) < 0)
            return -1;
        off += n;
        if (path[off] == '\0')
            return 0;
    }
}

/* Fetch captured file bytes (binary-safe; same 6-byte packing as
 * app_clip_get). Returns the byte count copied, or -1 on error. */
static inline int app_file_read_get(app_t *a, uint8_t *buf, uint32_t cap)
{
    uint32_t off = 0, total = 0xFFFFFFFFu;
    if (a->win == APP_NO_WIN || !buf)
        return -1;
    for (;;) /* bound: GUI_FRD_MAX/6 calls */
    {
        uint64_t m[4];
        long r;
        uint64_t v;
        uint32_t i, n;
        m[0] = GUI_RPC_W0(GUI_RPC_FILE_READ_GET, a->win);
        m[1] = off;
        m[2] = m[3] = 0;
        r = app_call(a, m);
        if (r == APP_ERR)
            return -1;
        v = (uint64_t)r;
        total = (uint32_t)(v >> 48);
        n = total > off ? total - off : 0u;
        if (n > 6u)
            n = 6u;
        for (i = 0; i < n && off + i < cap; i++) /* bound: 6 */
            buf[off + i] = (uint8_t)((v >> (8u * i)) & 0xFFu);
        off += n;
        if (off >= total || n == 0u)
            break;
    }
    return (int)(off < cap ? off : cap);
}

/* Fetch the file dialog's chosen path (same packing as app_clip_get). */
static inline int app_file_name(app_t *a, char *buf, uint32_t cap)
{
    uint32_t off = 0, total = 0xFFFFFFFFu;
    if (a->win == APP_NO_WIN || !buf || cap == 0u)
        return -1;
    buf[0] = '\0';
    for (;;) /* bound: result/6 calls */
    {
        uint64_t m[4];
        long r;
        uint64_t v;
        uint32_t i, n;
        m[0] = GUI_RPC_W0(GUI_RPC_FILEDLG_GET, a->win);
        m[1] = off;
        m[2] = m[3] = 0;
        r = app_call(a, m);
        if (r == APP_ERR)
            return -1;
        v = (uint64_t)r;
        total = (uint32_t)(v >> 48);
        n = total > off ? total - off : 0u;
        if (n > 6u)
            n = 6u;
        for (i = 0; i < n && off + i + 1u < cap; i++) /* bound: 6 */
            buf[off + i] = (char)((v >> (8u * i)) & 0xFFu);
        off += n;
        if (off >= total || n == 0u)
            break;
    }
    buf[off < cap ? off : cap - 1u] = '\0';
    return (int)(off < cap ? off : cap - 1u);
}

/* Close this app's window on demand. The server answers with a close event
 * like a caption click; the app exits after app_live() reaches 0. */
static inline void app_destroy(app_t *a)
{
    uint64_t m[4];
    if (a->win == APP_NO_WIN)
        return;
    m[0] = GUI_RPC_W0(GUI_RPC_WM_DESTROY, a->win);
    m[1] = m[2] = m[3] = 0;
    (void)app_call(a, m);
    app_drop(a, a->win);
}

/* ---- paint primitives -------------------------------------------------- */

/* One exact-colour rectangle (client-local). */
static inline void app_fill(app_t *a, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    if (w == 0u || h == 0u)
        return;
    app_paint(a, GUI_RPC_WM_PAINT, a->win, ((uint64_t)x << 16) | y, ((uint64_t)w << 16) | h, rgb & 0x00FFFFFFu);
}

/* The 98 relief: a 1px highlight on the top/left, shadow on bottom/right. */
static inline void app_bevel(app_t *a, uint32_t x, uint32_t y, uint32_t w, uint32_t h, int raised)
{
    uint32_t hi = raised ? WIN98_HI : WIN98_SHADOW;
    uint32_t lo = raised ? WIN98_SHADOW : WIN98_HI;
    if (w < 2u || h < 2u)
        return;
    app_fill(a, x, y, w, 1u, hi);
    app_fill(a, x, y, 1u, h, hi);
    app_fill(a, x, y + h - 1u, w, 1u, lo);
    app_fill(a, x + w - 1u, y, 1u, h, lo);
}

static inline uint32_t app_glyph_adv(char c)
{
    unsigned idx = (unsigned)(unsigned char)c;
    if (idx >= 128u)
        idx = 0u;
    return text_adv(c, gui_font8x16[idx]);
}

static inline uint32_t app_text_w(const char *s)
{
    uint32_t w = 0;
    while (*s != '\0') /* bound: NUL-terminated */
    {
        w += app_glyph_adv(*s);
        s++;
    }
    return w;
}

/* Text in the UI font, clipped to `maxw` client pixels. The server inks up
 * to four glyphs per call with the same proportional advances, so runs are
 * cut at four cells and positioned by the app. `fg` is 24-bit RGB and the
 * background is whatever the caller already painted - a client fills the
 * cell (button face, display field) first. */
static inline void app_text(app_t *a, uint32_t x, uint32_t y, const char *s, uint32_t maxw, uint32_t fg)
{
    uint32_t used = 0;
    while (*s != '\0') /* bound: NUL-terminated */
    {
        char run[4];
        uint32_t n = 0, rcw = 0;
        while (n < 4u && s[n] != '\0') /* bound: 4 */
        {
            uint32_t adv = app_glyph_adv(s[n]);
            if (used + rcw + adv > maxw)
                break;
            rcw += adv;
            n++;
        }
        if (n == 0u)
            return;
        for (uint32_t i = 0; i < n; i++) /* bound: 4 */
            run[i] = s[i];
        {
            uint32_t chars = 0;
            for (uint32_t i = 0; i < n; i++) /* bound: 4 */
                chars |= (uint32_t)(uint8_t)run[i] << (8u * i);
            app_paint(a, GUI_RPC_WM_TEXT_RGB, a->win, ((uint64_t)(x + used) << 16) | y,
                      ((uint64_t)n << 24) | (fg & 0x00FFFFFFu), chars);
        }
        used += rcw;
        s += n;
    }
}

/* One push button: face, raised relief and a centred label, clipped so a
 * long caption never paints outside the control. */
static inline void app_button(app_t *a, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const char *label, int enabled)
{
    uint32_t lw, tx, ty;
    if (w < 2u || h < 2u)
        return;
    app_fill(a, x, y, w, h, WIN98_FACE);
    app_bevel(a, x, y, w, h, 1);
    if (!enabled)
    {
        app_fill(a, x + 1u, y + 1u, w - 2u, h - 2u, WIN98_FACE);
        app_fill(a, x, y, w, 1u, WIN98_LT);
        app_fill(a, x, y, 1u, h, WIN98_LT);
        app_fill(a, x, y + h - 1u, w, 1u, WIN98_SHADOW);
        app_fill(a, x + w - 1u, y, 1u, h, WIN98_SHADOW);
    }
    lw = app_text_w(label);
    if (lw + 4u > w)
        lw = w > 4u ? w - 4u : 0u;
    tx = x + (w - lw) / 2u;
    ty = y + (h - TEXT_GLYPH_H) / 2u + 2u;
    app_text(a, tx, ty, label, lw, enabled ? WIN98_TEXT : WIN98_TEXT_DIS);
}

/* Fixed-cell run: every glyph sits on an 8-pixel grid. A caret is
 * positioned at column * TEXT_GLYPH_W, so a proportional run would drift
 * away from it; the editor page uses this. */
static inline void app_text_grid(app_t *a, uint32_t x, uint32_t y, const char *s, uint32_t max, uint32_t fg)
{
    uint32_t i;
    for (i = 0; i < max && s[i] != '\0'; i++) /* bound: max */
        app_paint(a, GUI_RPC_WM_TEXT_RGB, a->win, ((uint64_t)(x + i * TEXT_GLYPH_W) << 16) | y,
                  ((uint64_t)1u << 24) | (fg & 0x00FFFFFFu), (uint32_t)(uint8_t)s[i]);
}

/* ---- client pixel primitives ------------------------------------------ *
 * The server inks rectangles, so a line or an outline is a run of 1x1
 * fills. These clip to the client box themselves: a call that would cross
 * it is denied and ends the paint batch, so the server never sees a stray
 * pixel. The integer shapes are the ones gui_hw.c draws for the server's
 * own panels, so an app and a hosted fallback outline a shape the same way.
 */
static inline void app_pixel(app_t *a, int32_t x, int32_t y, uint32_t rgb)
{
    if (x < 0 || y < 0 || (uint32_t)x >= a->cw || (uint32_t)y >= a->ch)
        return;
    app_fill(a, (uint32_t)x, (uint32_t)y, 1u, 1u, rgb);
}

/* Bresenham between two inclusive endpoints. */
static inline void app_line(app_t *a, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t rgb)
{
    int32_t dx = x1 > x0 ? x1 - x0 : x0 - x1;
    int32_t dy = y1 > y0 ? y1 - y0 : y0 - y1;
    int32_t sx = x0 < x1 ? 1 : -1;
    int32_t sy = y0 < y1 ? 1 : -1;
    int32_t err = (dy > dx ? -dy : dx) / 2;
    for (;;) /* bound: the client width plus height */
    {
        app_pixel(a, x0, y0, rgb);
        if (x0 == x1 && y0 == y1)
            break;
        {
            int32_t e2 = err;
            if (e2 > -dx)
            {
                err -= dy;
                x0 += sx;
            }
            if (e2 < dy)
            {
                err += dx;
                y0 += sy;
            }
        }
    }
}

/* Axis-aligned rectangle outline through four sides. */
static inline void app_rect_outline(app_t *a, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t rgb)
{
    if (w <= 0 || h <= 0)
        return;
    app_line(a, x, y, x + w - 1, y, rgb);
    app_line(a, x, y + h - 1, x + w - 1, y + h - 1, rgb);
    app_line(a, x, y, x, y + h - 1, rgb);
    app_line(a, x + w - 1, y, x + w - 1, y + h - 1, rgb);
}

/* Outline of the ellipse inscribed in the rx/ry box: a pixel is on the
 * outline when it is inside and a right/down neighbour is outside. Integer
 * arithmetic only, so no float and no libm in a freestanding app. */
static inline void app_ellipse(app_t *a, int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint32_t rgb)
{
    int64_t aa = (int64_t)rx * (int64_t)rx;
    int64_t bb = (int64_t)ry * (int64_t)ry;
    int64_t edge;
    int32_t dx, dy;
    if (rx <= 0 || ry <= 0)
    {
        app_pixel(a, cx, cy, rgb);
        return;
    }
    edge = aa * bb;
    for (dy = -ry; dy <= ry; dy++) /* bound: client height */
    {
        for (dx = -rx; dx <= rx; dx++) /* bound: client width */
        {
            int64_t in = (int64_t)dx * dx * bb + (int64_t)dy * dy * aa;
            int64_t in_r = (int64_t)(dx + 1) * (dx + 1) * bb + (int64_t)dy * dy * aa;
            int64_t in_d = (int64_t)dx * dx * bb + (int64_t)(dy + 1) * (dy + 1) * aa;
            if (in <= edge && (in_r > edge || in_d > edge))
                app_pixel(a, cx + dx, cy + dy, rgb);
        }
    }
}

/* ---- console ----------------------------------------------------------- *
 * The console service takes the same key events the desktop's own key
 * handler sends, and forwards their ASCII to the TTY: that is this
 * desktop's paste path (there is no clipboard service). Character Map
 * copies through it and the Editor's Save types the shell command that
 * writes the page. It is an ordinary message to another service, so an app
 * needs no extra privilege - but it must pace itself, because the console
 * drains one message per slice and drops a forward when the TTY queue is
 * full. */
#define APP_CONSOLE_TID 3u

typedef union {
    msg_key_event_t ev;
    uint64_t w[3]; /* the struct's six 32-bit fields, word-aligned */
} app_key_event_t;

static inline int app_type_char(char c)
{
    app_key_event_t k;
    k.ev.msg_type = MSG_GUI_KEY_EVENT;
    k.ev.msg_id = 0u;
    k.ev.keycode = 0u;
    k.ev.ascii = (uint32_t)(uint8_t)c;
    k.ev.modifiers = 0u;
    k.ev.pressed = 1u;
    return (int)APP_ASEND(APP_CONSOLE_TID, k.w, 3u);
}

/* Type a whole string at the console prompt, one character per slice: the
 * console and TTY each take one message per scheduling round, so yielding
 * between keys is what keeps a long command from being dropped halfway. A
 * full queue is retried, never skipped - a half-typed command would run as
 * a broken one. */
static inline void app_type(const char *s)
{
    while (*s != '\0') /* bound: NUL-terminated */
    {
        while (app_type_char(*s) < 0)
            (void)u_yield();
        s++;
        (void)u_yield();
    }
}

/* ---- input ------------------------------------------------------------- */

/* Next event, close included. Blocks when the queue is empty. A GUI_EV_CLOSE
 * event is delivered to the caller (after the window is forgotten), so an
 * app with two windows can keep running for the other one; a close that is
 * not for a window this app owns is dropped. */
static inline int app_next_any(app_t *a, app_event_t *out)
{
    for (;;) /* bound: blocks until an event or close */
    {
        if (a->qn > 0u)
        {
            *out = a->q[a->head];
            a->head = (uint8_t)((a->head + 1u) % APP_EVQ);
            a->qn--;
            if ((uint32_t)out->w[0] == GUI_EV_CLOSE)
                app_drop(a, (uint32_t)out->w[1]);
            else if ((uint32_t)out->w[0] == GUI_EV_SIZE)
                (void)app_resize_window(a, out);
            return 1;
        }
        {
            uint64_t in[4];
            unsigned long sender = 0;
            long rc = APP_RECV(a->tid, in, 4u, &sender, 0, 0);
            if (rc <= 0)
                return 0;
            if (sender != APP_GUI_TID || !app_is_event(in, rc))
                continue; /* stray reply from a call that already returned */
            if ((uint32_t)in[0] == GUI_EV_CLOSE && app_win_of(a, (uint32_t)in[1]) == 0)
                continue; /* another app's window, or one already dropped */
            if ((uint32_t)in[0] == GUI_EV_CLOSE)
                app_drop(a, (uint32_t)in[1]);
            out->w[0] = in[0];
            out->w[1] = in[1];
            out->w[2] = in[2];
            out->w[3] = in[3];
            if ((uint32_t)out->w[0] == GUI_EV_SIZE)
                (void)app_resize_window(a, out);
            return 1;
        }
    }
}

/* One-window contract, kept for the apps that own a single window: an event,
 * or 0 when the server closed the window and the app should exit. */
static inline int app_next(app_t *a, app_event_t *out)
{
    if (!app_next_any(a, out))
        return 0;
    if ((uint32_t)out->w[0] == GUI_EV_CLOSE)
        return 0;
    return 1;
}

/* Non-blocking dequeue for apps that poll between paints. */
static inline int app_poll(app_t *a, app_event_t *out)
{
    if (a->qn == 0u)
        return 0;
    *out = a->q[a->head];
    a->head = (uint8_t)((a->head + 1u) % APP_EVQ);
    a->qn--;
    if ((uint32_t)out->w[0] == GUI_EV_SIZE)
        (void)app_resize_window(a, out);
    return 1;
}

/* Event decoders: x/y are client-local, button is 1 (left) or 2 (right). */
static inline uint32_t app_ev_x(const app_event_t *e)
{
    return (uint32_t)(e->w[2] >> 16);
}
static inline uint32_t app_ev_y(const app_event_t *e)
{
    return (uint32_t)(e->w[2] & 0xFFFFu);
}
static inline uint32_t app_ev_button(const app_event_t *e)
{
    return (uint32_t)e->w[3] & 0xFFFFu;
}

#endif /* APP_H */
