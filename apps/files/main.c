/* apps/files/main.c - File System and Trash as one standalone app ELF.
 *
 * These two windows were always one model: deleting an entry in File System
 * is what makes it appear in Trash, and restoring or emptying Trash is what
 * makes it leave. Splitting them into two compartments would therefore need
 * a files service just to share the delete bits, so they are one app that
 * owns two windows - the reason the client library has APP_WINS 2.
 *
 * The desktop asks for a window with GUI_EV_OPEN and a role: on the first
 * request it spawns this app and sends the role, afterwards it just sends
 * the role again, and the app raises the window it already has. Whichever
 * window the user closes, the app keeps running for the other one and exits
 * when the last one goes.
 *
 * The model, the geometry and the row text/art are userspace/gui/explorer.h,
 * the same host-tested header the display server used when these were hosted
 * windows. Painting is the client ABI: every rectangle is a WM_PAINT and a
 * batch ends with COMPOSE. Icons are the desktop's own 16x16 art, drawn as
 * runs of one colour per row, so a row costs a few dozen fills instead of
 * one call per pixel.
 */
#include "../lib/app.h"

#include "gui/chrome.h"
#include "gui/explorer.h"
#include "gui/icons.h"
#include "gui/input.h"
#include "gui/text.h"

static app_t app;
static ex_state_t ex;
/* Window per role: EX_ROLE_FILES and EX_ROLE_TRASH. APP_NO_WIN until the
 * role has been asked for (or after the server closed it). */
static uint32_t role_win[2] = {APP_NO_WIN, APP_NO_WIN};
/* One selection per window, like the hosted pair: a row highlighted in
 * File System is not a row highlighted in Trash. */
static int ex_sel = -1;
static int tr_sel = -1;

static void fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    app_fill(&app, x, y, w, h, rgb);
}

/* The node under the File System selection, or EX_NONE. */
static uint32_t ex_sel_id(void)
{
    return ex_sel >= 0 ? ex_child_nth(&ex, ex.folder, (uint32_t)ex_sel) : (uint32_t)EX_NONE;
}

/* "<n> <noun>" for a status bar; the caller owns the buffer. */
static void status_line(uint32_t n, const char *noun, char *buf, uint32_t cap)
{
    uint32_t len = ui_num_str(n, buf);
    uint32_t i = 0;
    if (len + 2u < cap)
    {
        buf[len++] = ' ';
        while (noun[i] != '\0' && len + 1u < cap) /* bound: cap */
            buf[len++] = noun[i++];
    }
    buf[len] = '\0';
}

/* ---- icons ------------------------------------------------------------- */

/* One pixel of the half-size sample: the top-left of the 2x2 block, else the
 * first non-transparent neighbour. Same rule as icons.h's icon_put, so the
 * row icon is the desktop glyph reduced, not a different drawing. */
static uint32_t icon_px(const char *const *art, uint32_t c, uint32_t r)
{
    uint32_t col = icon_art_px(art, c * 2u, r * 2u);
    if (col == ICON_TRANSPARENT)
        col = icon_art_px(art, c * 2u + 1u, r * 2u);
    if (col == ICON_TRANSPARENT)
        col = icon_art_px(art, c * 2u, r * 2u + 1u);
    if (col == ICON_TRANSPARENT)
        col = icon_art_px(art, c * 2u + 1u, r * 2u + 1u);
    return col;
}

/* A 16x16 icon at (x,y): per row, one fill per run of the same colour.
 * Transparent pixels are skipped, so the background the caller painted
 * (white page or the selection blue) shows through. */
static void icon_at(uint32_t x, uint32_t y, const char *const *art)
{
    uint32_t r;
    for (r = 0; r < 16u; r++) /* bound: 16 */
    {
        uint32_t c = 0u;
        while (c < 16u) /* bound: 16 */
        {
            uint32_t col = icon_px(art, c, r);
            uint32_t start;
            if (col == ICON_TRANSPARENT)
            {
                c++;
                continue;
            }
            start = c;
            while (c < 16u && icon_px(art, c, r) == col) /* bound: 16 */
                c++;
            fill(x + start, y + r, c - start, 1u, col);
        }
    }
}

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
