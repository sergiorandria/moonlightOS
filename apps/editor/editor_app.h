/*
 * editor_app.h - event loop and application entry point.
 *
 * Verbatim split from apps/editor/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares editor state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_EDITOR_APP_H
#define APPS_EDITOR_APP_H

int app_main(void)
{
    app_event_t ev;

    ed_init(&ed);
    if (app_open_menu(&app, (uint32_t)ED_CLIENT_W, (uint32_t)ED_CLIENT_H, "Editor") != 0)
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
        case GUI_EV_FILEDLG:
            /* File dialog answers. Save As: fetch the path, repoint Save
             * at it and write there. Open: fetch the path and start the
             * readback capture (GUI_EV_FILEREAD completes it). */
            if (ed_save_as_pending)
            {
                ed_save_as_pending = 0;
                if ((uint32_t)ev.w[2] == GUI_FDLG_OK)
                {
                    char path[128];
                    if (app_file_name(&app, path, (uint32_t)sizeof(path)) > 0)
                    {
                        uint32_t k = 0;
                        while (path[k] != '\0' && k < (uint32_t)sizeof(ed_name) - 1u)
                        {
                            ed_name[k] = path[k];
                            k++;
                        }
                        ed_name[k] = '\0';
                        save_page();
                    }
                }
            }
            else if (ed_open_pending)
            {
                ed_open_pending = 0;
                if ((uint32_t)ev.w[2] == GUI_FDLG_OK)
                {
                    char path[128];
                    if (app_file_name(&app, path, (uint32_t)sizeof(path)) > 0 &&
                        app_file_read(&app, path) == 0)
                    {
                        uint32_t k = 0;
                        while (path[k] != '\0' && k < (uint32_t)sizeof(ed_read_path) - 1u)
                        {
                            ed_read_path[k] = path[k];
                            k++;
                        }
                        ed_read_path[k] = '\0';
                        ed_read_pending = 1;
                    }
                }
            }
            break;
        case GUI_EV_FILEREAD:
            if (ed_read_pending)
            {
                ed_read_pending = 0;
                if ((uint32_t)ev.w[2] == GUI_READ_OK)
                {
                    static uint8_t data[GUI_FRD_MAX];
                    int n = app_file_read_get(&app, data, (uint32_t)sizeof(data));
                    if (n >= 0)
                        load_readback(data, (uint32_t)n);
                }
                else
                {
                    char msg[96];
                    uint32_t k = 0, j;
                    const char *pre = "Cannot open ";
                    for (j = 0; pre[j] != '\0' && k < (uint32_t)sizeof(msg) - 1u; j++)
                        msg[k++] = pre[j];
                    for (j = 0; ed_read_path[j] != '\0' && k < (uint32_t)sizeof(msg) - 1u; j++)
                        msg[k++] = ed_read_path[j];
                    msg[k] = '\0';
                    (void)app_message(&app, msg, 0);
                }
            }
            break;
        case GUI_EV_MOUSE_DOWN:
            if (app_ev_button(&ev) != 1u)
                break;
            if (ed_save_hit(app_ev_x(&ev), app_ev_y(&ev)))
            {
                save_page();
                break;
            }
            {
                uint32_t row, col;
                if (ed_page_hit_client(app_ev_x(&ev), app_ev_y(&ev), app.cw, app.ch, &row, &col))
                {
                    int old = (int)ed.row;
                    ed_place(&ed, row, col);
                    repaint_after(old, (int)ed.row, 0);
                }
            }
            break;
        case GUI_EV_SIZE:
            /* The server granted a new client: recompute every band from
             * app.cw/app.ch and repaint the whole window. The document grid
             * is fixed, so the extra page is white space, as in Notepad. */
            paint_all();
            break;
        case GUI_EV_KEY: {
            uint32_t code = (uint32_t)ev.w[2];
            kbd_modifiers_t mods = {0};
            if (((uint32_t)ev.w[3] & 0xFFFFu) == 0u) /* press only */
                break;
            mods.shift = (((uint32_t)ev.w[3] >> 16) & KEY_MOD_SHIFT) != 0u;
            mods.ctrl = (((uint32_t)ev.w[3] >> 16) & KEY_MOD_CTRL) != 0u;
            mods.alt = (((uint32_t)ev.w[3] >> 16) & KEY_MOD_ALT) != 0u;
            if (mods.ctrl)
            {
                if (code == KEY_S)
                    save_page();
                else if (code == KEY_C)
                    copy_doc();
                else if (code == KEY_V)
                    paste_clip();
                break; /* other Ctrl chords belong to the console */
            }
            (void)key_press(code, (char)keycode_to_ascii((uint16_t)code, &mods));
            break;
        }
        default:
            break; /* motion/up/right-click do not change the page */
        }
    }
    return 0;
}

#endif /* APPS_EDITOR_APP_H */
