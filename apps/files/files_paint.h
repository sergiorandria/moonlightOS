/*
 * files_paint.h - File System, Trash and batch repaint.
 *
 * Verbatim split from apps/files/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares window state,
 * explorer model and painting helpers defined in earlier headers.
 */
#ifndef APPS_FILES_PAINT_H
#define APPS_FILES_PAINT_H

/* ---- File System window ------------------------------------------------ */

static void paint_files(void)
{
    uint32_t sid = role_win[EX_ROLE_FILES];
    uint32_t r, cw, ch, rows, status_y, name_w, name_avail;
    char path[64];
    char line[24];
    uint32_t hy;

    if (sid == APP_NO_WIN || !app_select(&app, sid))
        return;
    cw = app.cw;
    ch = app.ch;
    rows = ex_rows(ch);
    status_y = ex_status_y(ch);
    name_w = cw > 241u ? 241u : cw;
    name_avail = name_w > 26u ? name_w - 26u : 0u;

    /* Toolbar: one flat face-grey band under a 1px shadow rule - the 98
     * command bar, with the buttons standing on it. */
    fill(0, 0, cw, EX_TOOLBAR_H, WIN98_FACE);
    fill(0, EX_TOOLBAR_H - 1u, cw, 1u, WIN98_SHADOW);
    app_button(&app, ex_btn_x(EX_BTN_BACK), EX_BTN_Y, EX_BTN_W, EX_BTN_H, "Back", ex_can_back(&ex));
    app_button(&app, ex_btn_x(EX_BTN_UP), EX_BTN_Y, EX_BTN_W, EX_BTN_H, "Up", ex_can_up(&ex));
    app_button(&app, ex_btn_x(EX_BTN_DEL), EX_BTN_Y, EX_BTN_W, EX_BTN_H, "Delete",
               ex_sel >= 0 && ex_deletable(ex_sel_id()));

    /* Address strip: label, then the sunken white field with the path. A
     * narrow window keeps the label and drops the field rather than letting
     * a subtraction wrap into a huge rectangle. */
    fill(0, EX_TOOLBAR_H, cw, EX_ADDRESS_H, WIN98_FACE);
    app_text(&app, 6u, EX_TOOLBAR_H + 3u, "Address", 56u, WIN98_TEXT);
    if (cw > 68u)
    {
        fill(62u, EX_TOOLBAR_H + 1u, cw - 68u, EX_ADDRESS_H - 2u, WIN98_CLIENT_BG);
        app_bevel(&app, 62u, EX_TOOLBAR_H + 1u, cw - 68u, EX_ADDRESS_H - 2u, 0);
        ex_path(&ex, path, (uint32_t)sizeof(path));
        if (cw > 74u)
            app_text(&app, 68u, EX_TOOLBAR_H + 3u, path, cw - 74u, WIN98_TEXT);
    }

    /* Column header: two raised cells, each caption on its own raised face.
     * The Type cell exists only while the client is wide enough for it. */
    hy = EX_TOOLBAR_H + EX_ADDRESS_H;
    fill(0, hy, cw, EX_HEADER_H, WIN98_FACE);
    app_bevel(&app, 0, hy, name_w, EX_HEADER_H, 1);
    if (cw > 241u)
        app_bevel(&app, 241u, hy, cw - 241u, EX_HEADER_H, 1);
    if (name_avail > 0u)
        app_text(&app, 24u, hy + 2u, "Name", name_avail, WIN98_TEXT);
    if (cw > 252u)
        app_text(&app, 250u, hy + 2u, "Type", cw - 252u, WIN98_TEXT);

    /* Rows: white page down to the status bar, one entry per live child.
     * The row count follows the client height. */
    fill(0, EX_ROWS_Y, cw, status_y - EX_ROWS_Y, WIN98_CLIENT_BG);
    for (r = 0; r < rows; r++) /* bound: ex_rows(client height) */
    {
        uint32_t id = ex_child_nth(&ex, ex.folder, r);
        uint32_t ry = EX_ROWS_Y + r * EX_ROW_H;
        int sel;
        if (id == (uint32_t)EX_NONE)
            break;
        sel = ((int)r == ex_sel);
        if (sel)
            fill(0, ry, cw, EX_ROW_H, WIN98_SELECT);
        icon_at(6u, ry + 2u, ex_icon_art(id));
        if (name_avail > 0u)
            app_text(&app, 24u, ry + 2u, ex_name(id), name_avail,
                     sel ? WIN98_SELECT_FG : WIN98_TEXT);
        if (cw > 252u)
            app_text(&app, 250u, ry + 2u, ex_type_name(id), cw - 252u,
                     sel ? WIN98_SELECT_FG : WIN98_TEXT);
    }

    /* Status bar: face grey under a 1px shadow line, live count. */
    fill(0, status_y, cw, EX_STATUS_H, WIN98_FACE);
    fill(0, status_y, cw, 1u, WIN98_SHADOW);
    status_line(ex_child_count(&ex, ex.folder), "object(s)", line, (uint32_t)sizeof(line));
    /* y+1: the 18px band holds a 16px cell, and a text call that would end
     * past the client height is denied whole (the hosted painter clipped). */
    if (cw > 8u)
        app_text(&app, 6u, status_y + 1u, line, cw - 8u, WIN98_TEXT);
}

/* ---- Trash window ------------------------------------------------------ */

static void paint_trash(void)
{
    uint32_t sid = role_win[EX_ROLE_TRASH];
    uint32_t r, n = ex_trash_count(&ex), cw, ch, rows, status_y;
    char line[24];

    if (sid == APP_NO_WIN || !app_select(&app, sid))
        return;
    cw = app.cw;
    ch = app.ch;
    rows = tr_rows(ch);
    status_y = tr_status_y(ch);

    /* Same command band and header as File System: the two windows are one
     * application, so they must not use two different toolbars. */
    fill(0, 0, cw, EX_TOOLBAR_H, WIN98_FACE);
    fill(0, EX_TOOLBAR_H - 1u, cw, 1u, WIN98_SHADOW);
    app_button(&app, tr_btn_x(TR_BTN_RESTORE), EX_BTN_Y, TR_BTN_W, EX_BTN_H, "Restore", tr_sel >= 0 && n > 0u);
    app_button(&app, tr_btn_x(TR_BTN_EMPTY), EX_BTN_Y, TR_BTN_W, EX_BTN_H, "Empty", n > 0u);

    fill(0, EX_TOOLBAR_H, cw, EX_HEADER_H, WIN98_FACE);
    app_bevel(&app, 0, EX_TOOLBAR_H, cw, EX_HEADER_H, 1);
    if (cw > 26u)
        app_text(&app, 24u, EX_TOOLBAR_H + 2u, "Name", cw - 26u, WIN98_TEXT);

    fill(0, TR_ROWS_Y, cw, status_y - TR_ROWS_Y, WIN98_CLIENT_BG);
    for (r = 0; r < rows; r++) /* bound: tr_rows(client height) */
    {
        uint32_t id = ex_trash_at(&ex, r);
        uint32_t ry = TR_ROWS_Y + r * EX_ROW_H;
        int sel;
        if (id == (uint32_t)EX_NONE || r >= n)
            break;
        sel = ((int)r == tr_sel);
        if (sel)
            fill(0, ry, cw, EX_ROW_H, WIN98_SELECT);
        icon_at(6u, ry + 2u, icon_bin_full);
        if (cw > 26u)
            app_text(&app, 24u, ry + 2u, ex_name(id), cw - 26u,
                     sel ? WIN98_SELECT_FG : WIN98_TEXT);
    }

    fill(0, status_y, cw, 1u, WIN98_SHADOW);
    fill(0, status_y + 1u, cw, EX_STATUS_H - 1u, WIN98_FACE);
    if (cw > 8u)
    {
        if (n == 0u)
            app_text(&app, 6u, status_y + 1u, "Trash is empty", cw - 8u, WIN98_TEXT_DIS);
        else
        {
            status_line(n, n == 1u ? "item" : "items", line, (uint32_t)sizeof(line));
            app_text(&app, 6u, status_y + 1u, line, cw - 8u, WIN98_TEXT);
        }
    }
}

/* Repaint whichever windows exist, then end the batch: the COMPOSE reply
 * proves every fill above is already in the surfaces. */
static void repaint(void)
{
    paint_files();
    paint_trash();
    app_sync(&app);
}

#endif /* APPS_FILES_PAINT_H */
