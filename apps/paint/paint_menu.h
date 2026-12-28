/*
 * paint_menu.h - menu declaration and command dispatch.
 *
 * Verbatim split from apps/paint/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares paint state
 * and model helpers defined in earlier headers.
 */
#ifndef APPS_PAINT_MENU_H
#define APPS_PAINT_MENU_H

static void send_menu(void)
{
    (void)app_menu_bar(&app, 0u, "&File");
    (void)app_menu_item(&app, 0u, 0u, PA_CMD_NEW, 0u, "&New");
    (void)app_menu_sep(&app, 0u, 1u);
    (void)app_menu_item(&app, 0u, 2u, PA_CMD_EXIT, 0u, "E&xit");

    (void)app_menu_bar(&app, 1u, "&Image");
    (void)app_menu_item(&app, 1u, 0u, PA_CMD_CLEAR, 0u, "&Clear Image");

    (void)app_menu_bar(&app, 2u, "&View");
    (void)app_menu_item(&app, 2u, 0u, PA_CMD_TOOLBOX, MENU_F_CHECK | MENU_F_DISABLE,
                        "&Tool Box");
    (void)app_menu_item(&app, 2u, 1u, PA_CMD_COLORBOX, MENU_F_CHECK | MENU_F_DISABLE,
                        "&Color Box");

    (void)app_menu_bar(&app, 3u, "&Help");
    (void)app_menu_item(&app, 3u, 0u, PA_CMD_ABOUT, 0u, "&About Paint...");
}

/* One menu command. Returns 0 to keep running, -1 to exit. */
static int do_command(uint32_t cmd)
{
    switch (cmd)
    {
    case PA_CMD_NEW:
    case PA_CMD_CLEAR:
        clear_canvas();
        app_sync(&app);
        return 0;
    case PA_CMD_ABOUT:
        (void)app_message(&app,
                          "MoonlightOS Paint\n"
                          "Draw with the pencil, brush, line,\n"
                          "rectangle and ellipse tools.",
                          0);
        return 0;
    case PA_CMD_EXIT:
        app_destroy(&app);
        return -1;
    default:
        return 0;
    }
}

#endif /* APPS_PAINT_MENU_H */
