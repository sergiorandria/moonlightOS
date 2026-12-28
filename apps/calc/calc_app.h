/*
 * calc_app.h - event loop and application entry point.
 *
 * Verbatim split from calc/main.c; included only by main.c in
 * the calc single-TU build. Not standalone: shares app, calculator,
 * focus and letterbox state defined in earlier unity headers.
 */
#ifndef CALC_APP_H
#define CALC_APP_H

int app_main(void)
{
    app_event_t ev;
    int i;

    calc_init(&calc_state);
    focus_count = 0;
    for (i = 0;; i++) /* bound: CALC_ROWS*CALC_COLS */
    {
        int key;
        uint32_t x, y, w, h;
        if (!cell_at(i, &key, &x, &y, &w, &h))
            break;
        focus_count++;
    }

    if (app_open(&app, CALC_CLIENT_W, CALC_CLIENT_H, "Calculator") != 0)
        return 1;

    app_fill(&app, 0, 0, app.cw, app.ch, CALC_FACE);
    paint_display();
    paint_all();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_SIZE:
            /* New client: recentre the fixed pad on the surround and
             * repaint display and grid. */
            calc_recenter();
            app_fill(&app, 0, 0, app.cw, app.ch, CALC_FACE);
            paint_display();
            paint_all();
            break;
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) == 1u)
                mouse_down(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_KEY:
            key_event((uint32_t)ev.w[2], (uint32_t)ev.w[3] & 0xFFFFu, (uint32_t)ev.w[3] >> 16);
            break;
        default:
            break; /* motion/up/right-click do not change the calculator */
        }
    }
    return 0;
}

#endif /* CALC_APP_H */
