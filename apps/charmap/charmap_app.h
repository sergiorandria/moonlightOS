/*
 * charmap_app.h - event loop, clipboard shortcuts and application entry point.
 *
 * Verbatim split from charmap/main.c; included only by main.c in
 * the charmap single-TU build. Not standalone: shares app, charmap
 * model and letterbox state defined in earlier unity headers.
 */
#ifndef CHARMAP_APP_H
#define CHARMAP_APP_H

int app_main(void)
{
    app_event_t ev;

    cm_init(&cm);
    if (app_open(&app, CM_CLIENT_W, CM_CLIENT_H, "Character Map") != 0)
        return 1;
    paint_all();

    for (;;) /* bound: event loop; close returns 0 */
    {
        if (!app_next(&app, &ev))
            break;
        switch ((uint32_t)ev.w[0])
        {
        case GUI_EV_SIZE:
            /* New client: recentre the fixed grid on the surround and
             * repaint the whole window. */
            cm_recenter();
            paint_all();
            break;
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) == 1u)
                click(app_ev_x(&ev), app_ev_y(&ev));
            break;
        case GUI_EV_KEY:
            if (((uint32_t)ev.w[3] & 0xFFFFu) != 0u)
            {
                uint32_t code = (uint32_t)ev.w[2];
                if (((uint32_t)ev.w[3] >> 16) & KEY_MOD_CTRL)
                {
                    if (code == KEY_C)
                        (void)app_clip_set(&app, cm.text);
                    else if (code == KEY_V)
                    {
                        char buf[GUI_CLIP_MAX + 1];
                        int n = app_clip_get(&app, buf, (uint32_t)sizeof(buf));
                        int i;
                        for (i = 0; i < n; i++) /* bound: GUI_CLIP_MAX */
                            (void)cm_append(&cm, buf[i]);
                        if (n > 0)
                            paint_all();
                    }
                }
                else
                    key_press(code);
            }
            break;
        default:
            break;
        }
    }
    return 0;
}

#endif /* CHARMAP_APP_H */
