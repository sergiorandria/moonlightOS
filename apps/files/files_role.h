/*
 * files_role.h - window role creation and raising.
 *
 * Verbatim split from apps/files/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares window state,
 * explorer model and painting helpers defined in earlier headers.
 */
#ifndef APPS_FILES_ROLE_H
#define APPS_FILES_ROLE_H

/* ---- opening a role ---------------------------------------------------- */

/* Ask for one of the two windows: raise it when it exists, otherwise create
 * it at its default place and paint it. */
static void open_role(uint32_t role)
{
    if (role != EX_ROLE_FILES && role != EX_ROLE_TRASH)
        return;
    if (role_win[role] != APP_NO_WIN && app_select(&app, role_win[role]))
    {
        app_raise(&app);
        repaint();
        return;
    }
    if (role == EX_ROLE_TRASH)
    {
        if (app_create_at(&app, GUI_WM_ANY_ID, TR_WIN_X, TR_WIN_Y, TR_CLIENT_W, TR_CLIENT_H, "Trash") != 0)
            return;
    }
    else if (app_create_at(&app, GUI_WM_ANY_ID, EX_WIN_X, EX_WIN_Y, EX_CLIENT_W, EX_CLIENT_H, "File System") != 0)
        return;
    role_win[role] = app.win;
    repaint();
}

#endif /* APPS_FILES_ROLE_H */
