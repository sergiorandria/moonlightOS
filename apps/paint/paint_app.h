/*
 * paint_app.h - event loop and application entry point.
 *
 * Verbatim split from apps/paint/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares paint state
 * and model helpers defined in earlier headers.
 */
#ifndef APPS_PAINT_APP_H
#define APPS_PAINT_APP_H

int app_main(void)
{
    app_event_t ev;

    pa_init(&pa);
    if (app_open_menu(&app, PA_CLIENT_W, PA_CLIENT_H, "Paint") != 0)
        return 1;
    send_menu();
    paint_all();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_COMMAND:
            if (do_command((uint32_t)ev.w[2]) < 0)
                return 0;
            break;
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) == 1u)
                press(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_MOUSE_MOVE:
            drag(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_MOUSE_UP:
            release(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_KEY:
            if (((uint32_t)ev.w[3] & 0xFFFFu) != 0u)
                key_press((uint32_t)ev.w[2]);
            break;
        case GUI_EV_PAINT:
            /* The server could not preserve the pixels across a resize
             * (or restored the window): ink the whole client again. */
            paint_all();
            break;
        case GUI_EV_SIZE:
            /* The server reallocated the surface and preserved the
             * overlap: redraw the chrome at the new size and blank only
             * the newly exposed sheet. The drawing itself survives. */
            if (pa_prev_cw == 0u)
                paint_all();
            else
                paint_resized();
            break;
        default:
            break;
        }
    }
    return 0;
}

#endif /* APPS_PAINT_APP_H */
