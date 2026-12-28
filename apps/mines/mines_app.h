/*
 * mines_app.h - event loop and application entry point.
 *
 * Verbatim split from mines/main.c; included only by main.c in
 * the mines single-TU build. Not standalone: shares app, game and
 * letterbox state defined in earlier unity headers.
 */
#ifndef MINES_APP_H
#define MINES_APP_H

int app_main(void)
{
    app_event_t ev;

    if (app_open(&app, MS_CLIENT_W, MS_CLIENT_H, "Minesweeper") != 0)
        return 1;
    /* A client has no clock or RNG endpoint, so the compartment tid is the
     * only varying number available; successive games still differ because
     * the xorshift state advances across them. */
    ms_init(&game, 0x2545F491u ^ (uint32_t)app.tid);
    paint_all();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_SIZE:
            /* New client: recentre the fixed board on the surround and
             * repaint it whole (the server cleared the new surface). */
            ms_recenter();
            paint_all();
            break;
        case GUI_EV_MOUSE_DOWN:
            mouse_down(app_ev_x(&ev), app_ev_y(&ev), app_ev_button(&ev));
            break;
        case GUI_EV_MOUSE_UP:
            mouse_up(app_ev_x(&ev), app_ev_y(&ev), app_ev_button(&ev));
            break;
        case GUI_EV_KEY:
            if ((uint32_t)ev.w[3] & 0xFFFFu) /* press only */
            {
                uint32_t code = (uint32_t)ev.w[2];
                if (code == KEY_R)
                {
                    ms_reset(&game);
                    paint_all();
                }
            }
            break;
        default:
            break; /* motion/right-up do not change the board */
        }
    }
    return 0;
}

#endif /* MINES_APP_H */
