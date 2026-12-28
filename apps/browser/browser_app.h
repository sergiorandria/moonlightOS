/*
 * browser_app.h - event loop and application entry point.
 *
 * Verbatim split from apps/browser/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares browser state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_BROWSER_APP_H
#define APPS_BROWSER_APP_H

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

#endif /* APPS_BROWSER_APP_H */
