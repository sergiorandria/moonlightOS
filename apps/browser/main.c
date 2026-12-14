/* apps/browser/main.c - the Browser as a standalone app ELF.
 *
 * The model is userspace/gui/browser.h (URL editing, history, the HTML
 * stripper's line table) and the transport is userspace/gui/browser_tunnel.h
 * (one TCP socket to tools/moon_proxy.py, AEAD-framed request/response). Both
 * are shared with the server-hosted fallback, so this file is only the
 * window: a 400x300 client with a command band, a 15-row text page and a
 * status strip.
 *
 * The fetch is a synchronous round trip - the app blocks until the proxy
 * answers or the receive budget expires - but here that is harmless: the
 * compartment is not the display server, so the desktop keeps painting and
 * routing input while a host fetch runs. The busy status is painted and
 * presented BEFORE the tunnel call, which is the difference between a
 * window that says what it is doing and one that looks hung.
 *
 * The host proxy is the TLS endpoint: the guest has no certificate store,
 * so it does not pretend to verify a site. See docs/ARCHITECTURE.md.
 */
#include "../lib/app.h"

#include "gui/browser.h"
#include "gui/browser_tunnel.h"
#include "gui/input.h"

#define BR_CLIENT_W 400u
#define BR_CLIENT_H 300u
#define BR_WIN_X 74u
#define BR_WIN_Y 36u
#define BR_TOOLBAR_H 28u
#define BR_STATUS_Y 278u
#define BR_STATUS_H 22u
#define BR_TEXT_X 6u
#define BR_TEXT_Y 32u

_Static_assert(BR_TEXT_Y + BR_ROWS * 16u <= BR_STATUS_Y, "browser rows fit the page");

static app_t app;
static br_state br;
static br_net_t net;

/* Dynamic bands for a resized client: the toolbar and status strip are
 * fixed, the text page gets as many whole 16px rows as fit between them. */
static uint32_t br_status_y(void)
{
    return app.ch > BR_STATUS_H ? app.ch - BR_STATUS_H : 0u;
}

static uint32_t br_page_rows(void)
{
    uint32_t sy = br_status_y();
    return sy > BR_TEXT_Y ? (sy - BR_TEXT_Y) / 16u : 0u;
}

/* Last URL that produced a page, distinct from the address box while the
 * user is editing. History stores this, not a half-typed address. */
static char br_current[BR_MAX_URL + 1];
/* The address box has no caret, so it needs one explicit rule instead: while
 * this is set the box shows a URL the user did not type (the page just
 * loaded, or the box was clicked) and is PAINTED as selected. The next
 * printable key or Backspace replaces the whole address, which is the
 * behaviour a selected field has everywhere else. */
static int br_addr_sel;

/* A GUI event that landed while a net reply was awaited is input, not a
 * stray: queue it for the event loop. Anything else is dropped. */
static int br_app_foreign(void *ctx, const uint64_t *in, long n, unsigned long sender)
{
    (void)ctx;
    if (sender == APP_GUI_TID && app_is_event(in, n))
    {
        app_queue(&app, in);
        return 1;
    }
    return 0;
}

static uint32_t br_str_put(char *dst, uint32_t cap, const char *src)
{
    uint32_t n = 0;
    while (src && src[n] != '\0' && n + 1u < cap) /* bound: cap */
    {
        dst[n] = src[n];
        n++;
    }
    dst[n] = '\0';
    return n;
}

static void br_status_text(char *buf, uint32_t cap)
{
    uint32_t n;
    if (br.status == 1u)
    {
        br_str_put(buf, cap, "Tunnel: fetching...");
        return;
    }
    if (br.status == 2u)
    {
        n = br_str_put(buf, cap, "Tunnel ok: ");
        if (n + 8u < cap)
        {
            n += ui_num_str((uint32_t)br.status_code, buf + n);
            buf[n] = '\0';
            n += br_str_put(buf + n, cap - n, " bytes");
        }
        return;
    }
    if (br.status == 3u)
    {
        n = br_str_put(buf, cap, "Tunnel error");
        if (br.status_code != 0u && n + 12u < cap)
        {
            n += br_str_put(buf + n, cap - n, " (stage ");
            n += ui_num_str((uint32_t)br.status_code, buf + n);
            buf[n] = '\0';
            if (br.err_rc != 0u)
            {
                n += br_str_put(buf + n, cap - n, ": ");
                n += br_str_put(buf + n, cap - n, br_err_reason(br.err_rc));
                buf[n] = '\0';
            }
            n += br_str_put(buf + n, cap - n, ")");
        }
        else if (br.status_code == 0u)
            (void)br_str_put(buf, cap, "Error page from the proxy");
        return;
    }
    (void)br_str_put(buf, cap, "Tunnel: 10.0.2.2:8088");
}

static void paint_all(void)
{
    uint32_t r, cw, rows, status_y, ind_x, addr_w;
    char status[64];
    char ind[16];

    cw = app.cw;
    rows = br_page_rows();
    status_y = br_status_y();

    app_fill(&app, 0, 0, cw, app.ch, WIN98_FACE);
    app_fill(&app, 0, 0, cw, BR_TOOLBAR_H, WIN98_FACE);
    app_fill(&app, 0, BR_TOOLBAR_H - 1u, cw, 1u, WIN98_SHADOW);

    app_button(&app, 4u, 3u, 34u, 21u, "Back", br.hist_n > 0u);
    app_button(&app, 40u, 3u, 38u, 21u, "Home", 1);
    app_button(&app, 80u, 3u, 40u, 21u, "Reload", br.url_len > 0u);
    app_button(&app, 122u, 3u, 26u, 21u, "Go", br.url_len > 0u);

    /* Address field: sunken white box, tail of the URL when it is longer
     * than the field so the caret end (the edit point) is always visible.
     * A URL the user has not typed yet is shown selected, because the next
     * keystroke replaces it. A narrow client drops the field entirely; the
     * buttons keep their own geometry. */
    addr_w = cw > 154u ? cw - 154u : 0u;
    if (addr_w > 0u)
    {
        const char *show = br.url;
        if (br.url_len > 28u)
            show = br.url + br.url_len - 28u;
        app_fill(&app, 150u, 3u, addr_w, 21u, WIN98_CLIENT_BG);
        app_bevel(&app, 150u, 3u, addr_w, 21u, 0);
        if (br_addr_sel && br.url_len > 0u)
        {
            if (addr_w > 4u)
                app_fill(&app, 152u, 5u, addr_w - 4u, 16u, WIN98_SELECT);
            app_text(&app, 154u, 5u, show, addr_w > 4u ? addr_w - 4u : 0u,
                     WIN98_SELECT_FG);
        }
        else
            app_text(&app, 154u, 5u, show, addr_w > 4u ? addr_w - 4u : 0u,
                     WIN98_TEXT);
    }

    /* The page: white paper, one fixed 8x16 cell per character. */
    app_fill(&app, 0, BR_TOOLBAR_H, cw, status_y - BR_TOOLBAR_H, WIN98_CLIENT_BG);
    for (r = 0; r < rows; r++) /* bound: br_page_rows() */
    {
        const char *ln = br_line(&br, (uint16_t)r);
        if (!ln)
            break;
        app_text_grid(&app, BR_TEXT_X, BR_TEXT_Y + r * 16u, ln, br_line_len(&br, (uint16_t)r), WIN98_TEXT);
    }

    /* Status strip: the tunnel state on the left, scroll position right. */
    app_fill(&app, 0, status_y, cw, BR_STATUS_H, WIN98_FACE);
    app_fill(&app, 0, status_y, cw, 1u, WIN98_SHADOW);
    br_status_text(status, sizeof(status));
    ind_x = cw > 62u ? cw - 62u : 0u;
    app_text(&app, 6u, status_y + 3u, status,
             ind_x > 12u ? ind_x - 12u : 0u, WIN98_TEXT);
    {
        uint32_t n = ui_num_str((uint32_t)br.scroll + 1u, ind);
        if (n + 1u < sizeof(ind))
        {
            ind[n++] = '/';
            n += ui_num_str((uint32_t)br.nlines, ind + n);
            ind[n] = '\0';
        }
        /* nlines can reach BR_MAX_LINES (3 digits), so leave room for
         * "999/999": 34 px showed only four glyphs ("1/150" read "1/15"). */
        if (ind_x > 0u)
            app_text(&app, ind_x, status_y + 3u, ind, 56u, WIN98_TEXT_DIS);
    }
    app_sync(&app);
}

static void browser_loaded(void)
{
    if (br.status != 1u && !(br.status == 3u && br.status_code != 0u))
        br_copy_url(br.url, br_current, sizeof(br_current));
    /* Whatever the outcome, the box now holds an address the user did not
     * just type, so it is selected again: the next keystroke starts a new
     * address instead of appending to the last one. */
    br_addr_sel = 1;
}

static void browser_fetch(void)
{
    /* Paint and present the busy status before the synchronous round trip.
     * The desktop keeps running (this is not its thread), but the window
     * otherwise shows the previous page until the fetch returns. */
    br.status = 1;
    br.status_code = 0;
    paint_all();
    (void)br_tunnel_fetch(&net, &br);
    browser_loaded();
    paint_all();
}

static void browser_go(void)
{
    if (br_current[0] != '\0')
        br_hist_push(&br, br_current);
    br_url_set(&br, br.url);
    browser_fetch();
}

static void browser_home(void)
{
    if (br_current[0] != '\0')
        br_hist_push(&br, br_current);
    br_url_set(&br, BR_HOME_URL);
    browser_fetch();
}

static void browser_back(void)
{
    if (br_back(&br))
        browser_fetch();
}

static void browser_reload(void)
{
    browser_fetch();
}

static void click(uint32_t lx, uint32_t ly)
{
    if (ly >= 3u && ly < 24u)
    {
        if (lx >= 4u && lx < 38u)
        {
            browser_back();
            return;
        }
        if (lx >= 40u && lx < 78u)
        {
            browser_home();
            return;
        }
        if (lx >= 80u && lx < 120u)
        {
            browser_reload();
            return;
        }
        if (lx >= 122u && lx < 148u)
        {
            browser_go();
            return;
        }
    }
    /* A press in the address field selects it, so the next key replaces the
     * URL instead of appending to it. The field ends 4px before the frame. */
    if (ly >= 3u && ly < 24u && lx >= 150u && lx + 4u < app.cw)
    {
        br_addr_sel = 1;
        paint_all();
    }
}

static void key_press(uint16_t code, uint32_t mods)
{
    char ch;
    kbd_modifiers_t km = {0};
    km.shift = (mods & KEY_MOD_SHIFT) != 0u;
    km.ctrl = (mods & KEY_MOD_CTRL) != 0u;
    km.alt = (mods & KEY_MOD_ALT) != 0u;

    if (km.ctrl && code == KEY_C)
    {
        (void)app_clip_set(&app, br.url);
        return;
    }
    if (code == KEY_ENTER || code == 96u)
    {
        browser_go();
        return;
    }
    if (code == KEY_BACKSPACE)
    {
        /* Backspace on the selected field clears the whole address, the way
         * a selected text box does; otherwise it deletes one character. */
        if (br_addr_sel)
        {
            br_url_clear(&br);
            br_addr_sel = 0;
            paint_all();
            return;
        }
        if (br_url_backspace(&br))
            paint_all();
        return;
    }
    if (code == KEY_UP)
    {
        br_scroll_by(&br, -1);
        paint_all();
        return;
    }
    if (code == KEY_DOWN)
    {
        br_scroll_by(&br, 1);
        paint_all();
        return;
    }
    if (code == KEY_PAGEUP)
    {
        int page = (int)br_page_rows();
        br_scroll_by(&br, -(page > 0 ? page : 1) + 1);
        paint_all();
        return;
    }
    if (code == KEY_PAGEDOWN)
    {
        int page = (int)br_page_rows();
        br_scroll_by(&br, (page > 0 ? page : 1) - 1);
        paint_all();
        return;
    }
    if (code == KEY_HOME)
    {
        br_scroll_by(&br, -(int)br.nlines);
        paint_all();
        return;
    }
    if (code == KEY_END)
    {
        br_scroll_by(&br, (int)br.nlines);
        paint_all();
        return;
    }
    ch = keycode_to_ascii(code, &km);
    if (ch >= ' ' && ch < 0x7F)
    {
        /* First keystroke on a selected address replaces it. */
        if (br_addr_sel)
        {
            br_url_clear(&br);
            br_addr_sel = 0;
        }
        if (br_url_insert(&br, ch))
            paint_all();
    }
}

void app_main(void)
{
    app_event_t ev;

    if (app_open(&app, BR_CLIENT_W, BR_CLIENT_H, "Browser") != 0)
        return;
    net.net_tid = BR_NET_TID;
    net.self_tid = (uint16_t)app.tid;
    net.foreign = br_app_foreign;
    net.ctx = 0;

    br_init(&br);
    br_addr_sel = 1;
    /* Fetch the proxy's home page on the first frame. An empty page waiting
     * for Enter is not a browser, and a host proxy that is not running has
     * to say so on the page instead of leaving the user to guess. */
    browser_home();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) == 1u)
                click(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_KEY:
            if (((uint32_t)ev.w[3] & 0xFFFFu) != 0u)
                key_press((uint16_t)(uint32_t)ev.w[2], ((uint32_t)ev.w[3] >> 16) & 0xFFFFu);
            break;
        case GUI_EV_SIZE:
            /* New client: refill the paper, recompute the row count and
             * repaint the whole window from app.cw/app.ch. */
            paint_all();
            break;
        default:
            break;
        }
    }
}
