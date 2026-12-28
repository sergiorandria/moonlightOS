/*
 * editor_menu.h - menu declaration and command dispatch.
 *
 * Verbatim split from apps/editor/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares editor state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_EDITOR_MENU_H
#define APPS_EDITOR_MENU_H

/* Declare the Notepad-shaped menu. Records are sent in paint order: a bar,
 * then its rows, so the server's item indexes match the template. */
static void send_menu(void)
{
    (void)app_menu_bar(&app, 0u, "&File");
    (void)app_menu_item(&app, 0u, 0u, ED_CMD_NEW, 0u, "&New");
    (void)app_menu_item(&app, 0u, 1u, ED_CMD_OPEN, 0u, "&Open...");
    (void)app_menu_item(&app, 0u, 2u, ED_CMD_SAVE, 0u, "&Save");
    (void)app_menu_item(&app, 0u, 3u, ED_CMD_SAVE_AS, 0u, "Save &As...");
    (void)app_menu_sep(&app, 0u, 4u);
    (void)app_menu_item(&app, 0u, 5u, ED_CMD_EXIT, 0u, "E&xit");

    (void)app_menu_bar(&app, 1u, "&Edit");
    (void)app_menu_item(&app, 1u, 0u, ED_CMD_UNDO, MENU_F_DISABLE, "&Undo");
    (void)app_menu_sep(&app, 1u, 1u);
    (void)app_menu_item(&app, 1u, 2u, ED_CMD_CUT, MENU_F_DISABLE, "Cu&t");
    (void)app_menu_item(&app, 1u, 3u, ED_CMD_COPY, 0u, "&Copy");
    (void)app_menu_item(&app, 1u, 4u, ED_CMD_PASTE, 0u, "&Paste");
    (void)app_menu_item(&app, 1u, 5u, ED_CMD_DELETE, 0u, "De&lete");
    (void)app_menu_sep(&app, 1u, 6u);
    (void)app_menu_item(&app, 1u, 7u, ED_CMD_SELECT_ALL, MENU_F_DISABLE, "Select &All");

    (void)app_menu_bar(&app, 2u, "&Search");
    (void)app_menu_item(&app, 2u, 0u, ED_CMD_FIND, MENU_F_DISABLE, "&Find...");
    (void)app_menu_item(&app, 2u, 1u, ED_CMD_FIND_NEXT, MENU_F_DISABLE, "Find &Next");
    (void)app_menu_sep(&app, 2u, 2u);
    (void)app_menu_item(&app, 2u, 3u, ED_CMD_WORD_WRAP,
                        MENU_F_CHECK | MENU_F_DISABLE, "&Word Wrap");

    (void)app_menu_bar(&app, 3u, "&Help");
    (void)app_menu_item(&app, 3u, 0u, ED_CMD_HELP_TOPICS, MENU_F_DISABLE, "&Help Topics");
    (void)app_menu_sep(&app, 3u, 1u);
    (void)app_menu_item(&app, 3u, 2u, ED_CMD_ABOUT, 0u, "&About Editor...");
}

/* One menu command. Returns 0 when the app should keep running, -1 to exit. */
static int do_command(uint32_t cmd)
{
    switch (cmd)
    {
    case ED_CMD_NEW: {
        uint32_t k = 0;
        ed_init(&ed);
        while (ED_PATH[k] != '\0' && k < (uint32_t)sizeof(ed_name) - 1u)
        {
            ed_name[k] = ED_PATH[k];
            k++;
        }
        ed_name[k] = '\0';
        paint_all();
        update_title();
        return 0;
    }
    case ED_CMD_SAVE:
        save_page();
        return 0;
    case ED_CMD_SAVE_AS:
        if (app_file_dialog(&app, GUI_FDLG_SAVE) == 0)
            ed_save_as_pending = 1;
        return 0;
    case ED_CMD_OPEN:
        if (app_file_dialog(&app, GUI_FDLG_OPEN) == 0)
            ed_open_pending = 1;
        return 0;
    case ED_CMD_DELETE:
    {
        int row0 = (int)ed.row;
        uint8_t used = ed.used;
        (void)ed_delete(&ed);
        repaint_after(row0, (int)ed.row, ed.used != used);
        return 0;
    }
    case ED_CMD_COPY:
        copy_doc();
        return 0;
    case ED_CMD_PASTE:
        paste_clip();
        return 0;
    case ED_CMD_ABOUT:
        (void)app_message(&app,
                          "MoonlightOS Editor\n"
                          "A small Win98-style text editor.\n"
                          "Menus and message boxes are server chrome.",
                          0);
        return 0;
    case ED_CMD_EXIT:
        app_destroy(&app);
        return -1;
    default:
        return 0;
    }
}

#endif /* APPS_EDITOR_MENU_H */
