/*
 * files_app.h - event loop and application entry point.
 *
 * Verbatim split from apps/files/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares window state,
 * explorer model and painting helpers defined in earlier headers.
 */
#ifndef APPS_FILES_APP_H
#define APPS_FILES_APP_H

/* Which role a window id belongs to, or -1 (an event for a window this app
 * has already dropped). */
static int role_of(uint32_t id)
{
    if (id == role_win[EX_ROLE_FILES])
        return (int)EX_ROLE_FILES;
    if (id == role_win[EX_ROLE_TRASH])
        return (int)EX_ROLE_TRASH;
    return -1;
}

int app_main(void)
{
    app_event_t ev;

    ex_init(&ex);
    if (app_connect(&app) != 0)
        return 1;

    for (;;) /* bound: event loop; exits when the last window is gone */
    {
        int role;
        if (!app_next_any(&app, &ev))
            break; /* the endpoint failed: nothing left to serve */
        role = role_of((uint32_t)ev.w[1]);
        if ((uint32_t)ev.w[0] == GUI_EV_OPEN)
            open_role((uint32_t)ev.w[1]);
        else if ((uint32_t)ev.w[0] == GUI_EV_SIZE)
        {
            /* The server granted one of the two windows a new client size.
             * Repaint both: each paint re-selects its window, which reads
             * the size app_resize_window() already recorded in its slot. */
            repaint();
        }
        else if ((uint32_t)ev.w[0] == GUI_EV_CLOSE)
        {
            /* app_next_any already dropped the window from the app; forget
             * the role so a later OPEN creates it again. */
            if (role >= 0)
                role_win[role] = APP_NO_WIN;
        }
        else if ((uint32_t)ev.w[0] == GUI_EV_MOUSE_DOWN)
        {
            if (role < 0)
                continue;
            if (app_ev_button(&ev) != 1u)
                continue;
            if (role == (int)EX_ROLE_TRASH)
                trash_click(app_ev_x(&ev), app_ev_y(&ev));
            else
                files_click(app_ev_x(&ev), app_ev_y(&ev));
        }
        else if ((uint32_t)ev.w[0] == GUI_EV_KEY)
        {
            if (role < 0)
                continue;
            if (((uint32_t)ev.w[3] & 0xFFFFu) == 0u)
                continue; /* release: nothing here holds a key */
            if (role == (int)EX_ROLE_TRASH)
                trash_key((uint16_t)(uint32_t)ev.w[2]);
            else
                files_key((uint16_t)(uint32_t)ev.w[2]);
        }
        if (app_live(&app) == 0)
            break; /* both windows closed: the compartment exits */
    }
    return 0;
}

#endif /* APPS_FILES_APP_H */
