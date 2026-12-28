/*
 * browser_state.h - geometry, browser state and small helpers.
 *
 * Verbatim split from apps/browser/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares browser state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_BROWSER_STATE_H
#define APPS_BROWSER_STATE_H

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

#endif /* APPS_BROWSER_STATE_H */
