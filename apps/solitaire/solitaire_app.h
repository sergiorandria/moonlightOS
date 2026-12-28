/*
 * solitaire_app.h - event loop and application entry point.
 *
 * Verbatim split from solitaire/main.c; included only by main.c in
 * the solitaire single-TU build. Not standalone: shares app, game,
 * seed and letterbox state defined in earlier unity headers.
 */
#ifndef SOLITAIRE_APP_H
#define SOLITAIRE_APP_H

int app_main(void)
{
    app_event_t ev;

    sol_deal(&sol, seed);
    if (app_open(&app, SOL_CLIENT_W, SOL_CLIENT_H, "Solitaire") != 0)
        return 1;
    paint_board();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_SIZE:
            /* New client: recentre the fixed table on the felt surround
             * and repaint the board whole. */
            sol_recenter();
            paint_board();
            break;
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) == 1u)
                board_click(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_KEY:
            if (((uint32_t)ev.w[3] & 0xFFFFu) == 0u)
                break;
            if ((uint32_t)ev.w[2] == KEY_N)
                new_deal();
            else if ((uint32_t)ev.w[2] == KEY_SPACE)
            {
                if (sol_auto(&sol))
                {
                    sol.won = (uint8_t)sol_win(&sol);
                    paint_board();
                }
            }
            break;
        default:
            break;
        }
    }
    return 0;
}

#endif /* SOLITAIRE_APP_H */
