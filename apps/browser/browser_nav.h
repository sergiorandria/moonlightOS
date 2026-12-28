/*
 * browser_nav.h - fetch, go, home, back and reload actions.
 *
 * Verbatim split from apps/browser/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares browser state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_BROWSER_NAV_H
#define APPS_BROWSER_NAV_H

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

#endif /* APPS_BROWSER_NAV_H */
