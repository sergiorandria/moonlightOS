/*
 * files_input.h - mouse and keyboard handling for both windows.
 *
 * Verbatim split from apps/files/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares window state,
 * explorer model and painting helpers defined in earlier headers.
 */
#ifndef APPS_FILES_INPUT_H
#define APPS_FILES_INPUT_H

/* ---- input ------------------------------------------------------------- */

/* A press inside the File System client area. Buttons first, then rows: the
 * same geometry the painter used. A second press on the selected row opens a
 * folder, which is this desktop's double-click. */
static void files_click(uint32_t lx, uint32_t ly)
{
    int btn, row;
    if (role_win[EX_ROLE_FILES] == APP_NO_WIN || !app_select(&app, role_win[EX_ROLE_FILES]))
        return;
    btn = ex_btn_at(lx, ly);
    if (btn >= 0)
    {
        if (btn == EX_BTN_BACK && ex_can_back(&ex))
        {
            ex_back(&ex);
            ex_sel = -1;
            repaint();
        }
        else if (btn == EX_BTN_UP && ex_can_up(&ex))
        {
            ex_up(&ex);
            ex_sel = -1;
            repaint();
        }
        else if (btn == EX_BTN_DEL && ex_deletable(ex_sel_id()))
        {
            if (ex_delete(&ex, ex_sel_id()))
            {
                ex_sel = -1;
                repaint();
            }
        }
        return;
    }
    row = ex_row_at_client(ly, app.ch);
    if (row < 0 || (uint32_t)row >= ex_child_count(&ex, ex.folder))
        return;
    if (ex_sel == row)
    {
        uint32_t id = ex_child_nth(&ex, ex.folder, (uint32_t)row);
        if (ex_is_folder(id))
        {
            ex_goto(&ex, id);
            ex_sel = -1;
            repaint();
        }
        return;
    }
    ex_sel = row;
    repaint();
}

static void trash_click(uint32_t lx, uint32_t ly)
{
    int btn, row;
    if (role_win[EX_ROLE_TRASH] == APP_NO_WIN || !app_select(&app, role_win[EX_ROLE_TRASH]))
        return;
    btn = tr_btn_at(lx, ly);
    if (btn == TR_BTN_RESTORE && tr_sel >= 0)
    {
        if (ex_restore(&ex, (uint32_t)tr_sel) != (uint32_t)EX_NONE)
        {
            tr_sel = -1;
            repaint();
        }
        return;
    }
    if (btn == TR_BTN_EMPTY)
    {
        ex_empty_trash(&ex);
        tr_sel = -1;
        repaint();
        return;
    }
    row = tr_row_at_client(ly, app.ch);
    if (row < 0 || (uint32_t)row >= ex_trash_count(&ex))
        return;
    tr_sel = row;
    repaint();
}

/* Keys are the same bindings the hosted windows had: arrows move the
 * selection (Left/Right alias Up/Down in a single column), Enter opens a
 * folder or restores the selected bin entry, Backspace goes up, Delete bins
 * the selected entry. */
static void files_key(uint16_t code)
{
    uint32_t count = ex_child_count(&ex, ex.folder);
    uint32_t id;
    switch (code)
    {
    case KEY_UP:
    case KEY_LEFT:
    case KEY_DOWN:
    case KEY_RIGHT: {
        uint32_t action = (code == KEY_UP || code == KEY_LEFT) ? (uint32_t)EX_NAV_UP : (uint32_t)EX_NAV_DOWN;
        int sel = ex_nav_step(ex_sel, count, action);
        if (sel != ex_sel)
        {
            ex_sel = sel;
            repaint();
        }
        return;
    }
    case KEY_ENTER:
        id = ex_sel_id();
        if (id != (uint32_t)EX_NONE && ex_is_folder(id))
        {
            ex_goto(&ex, id);
            ex_sel = -1;
            repaint();
        }
        return;
    case KEY_BACKSPACE:
        if (ex_can_up(&ex))
        {
            ex_up(&ex);
            ex_sel = -1;
            repaint();
        }
        return;
    case KEY_DELETE:
        if (ex_deletable(ex_sel_id()) && ex_delete(&ex, ex_sel_id()))
        {
            ex_sel = -1;
            repaint();
        }
        return;
    default:
        return;
    }
}

static void trash_key(uint16_t code)
{
    uint32_t n = ex_trash_count(&ex);
    switch (code)
    {
    case KEY_UP:
    case KEY_LEFT:
    case KEY_DOWN:
    case KEY_RIGHT:
        tr_sel =
            ex_nav_step(tr_sel, n, (code == KEY_UP || code == KEY_LEFT) ? (uint32_t)EX_NAV_UP : (uint32_t)EX_NAV_DOWN);
        repaint();
        return;
    case KEY_ENTER:
        if (tr_sel >= 0 && (uint32_t)tr_sel < n && ex_restore(&ex, (uint32_t)tr_sel) != (uint32_t)EX_NONE)
            tr_sel = -1;
        repaint();
        return;
    default:
        return;
    }
}

#endif /* APPS_FILES_INPUT_H */
