/* apps/editor/main.c - the Text Editor as a standalone app ELF.
 *
 * The document model is userspace/gui/editor.h, the same host-tested page
 * the display server used when the editor was a hosted window; this file is
 * the client half. It owns a window through lib/app.h and paints its client
 * area with RPC calls.
 *
 * SAVE is the one way out of the page, and it goes through the shell like
 * every other privileged action on this desktop: the document is serialised
 * to hex and typed at the prompt as `write [-a] -x <name> <bytes>`, where
 * <name> is the document's path (Save As repoints it through the server
 * file dialog). The console accepts key events from any service (that is
 * how the server typed for the hosted editor too), so the app needs no new
 * privilege - only the pacing in app_type(), which puts one character on
 * the console per slice. OPEN is the same path backwards: the server
 * types `cat -x <path>` and captures the hex off its own render stream
 * (gui/readback.h), so the page fills from the shell's file table.
 *
 * The page is a grid: the caret and the click hit test both use
 * ED_CELL_W/ED_CELL_H, so the glyphs are drawn one per fixed cell
 * (app_text_grid), never as a proportional run.
 */
#include "../lib/app.h"

#include "gui/editor.h"
#include "gui/input.h"

static app_t app;
static ed_t ed;

#define ED_PATH "/note.txt"
static char ed_name[64] = ED_PATH; /* the path Save writes; Save As repoints it */
static int ed_save_as_pending;     /* a Save As dialog is open for us */
static int ed_open_pending;        /* an Open dialog is open for us */
static int ed_read_pending;        /* a FILE_READ capture is running for us */
static char ed_read_path[64];      /* path the running read will name the doc */
#define ED_SAVE_CHUNK 40u /* document bytes per write command */
#define ED_CMD_MAX 128u

/* Menu command ids. The bar/item split mirrors Notepad's template (File,
 * Edit, Search, Help); only the ids are ours. A command the app cannot
 * honour is still listed and grayed, the way Notepad shows Undo/Cut with
 * nothing to act on. */
#define ED_CMD_NEW 1u
#define ED_CMD_SAVE 2u
#define ED_CMD_SAVE_AS 3u /* server file dialog */
#define ED_CMD_OPEN 4u    /* server file dialog + readback */
#define ED_CMD_EXIT 5u
#define ED_CMD_UNDO 10u /* grayed */
#define ED_CMD_CUT 11u  /* grayed */
#define ED_CMD_COPY 12u /* grayed */
#define ED_CMD_PASTE 13u
#define ED_CMD_DELETE 14u
#define ED_CMD_SELECT_ALL 15u /* grayed */
#define ED_CMD_FIND 20u       /* grayed: no find dialog yet */
#define ED_CMD_FIND_NEXT 21u  /* grayed */
#define ED_CMD_WORD_WRAP 22u  /* checked + grayed: this page never wraps */
#define ED_CMD_HELP_TOPICS 30u
#define ED_CMD_ABOUT 31u

static const char ed_hexdig[16] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};

/* Notepad's caption names the document (base name, 15 chars of caption)
 * and tells the user the page has unsaved edits. */
static char title_last[16];
static void update_title(void)
{
    const char *base = ed_name;
    const char *p;
    char title[16];
    uint32_t n = 0, k;
    int same;
    for (p = ed_name; *p != '\0'; p++)
        if (*p == '/')
            base = p + 1;
    while (base[n] != '\0' && n < 13u) /* bound: caption room */
    {
        title[n] = base[n];
        n++;
    }
    if (ed.dirty)
    {
        title[n++] = ' ';
        title[n++] = '*';
    }
    title[n] = '\0';
    same = 1;
    for (k = 0; k < n; k++)
        if (title[k] != title_last[k])
            same = 0;
    if (same && title_last[n] == '\0')
        return;
    for (k = 0; k <= n; k++)
        title_last[k] = title[k];
    app_title(&app, title);
}

static void paint_row(uint32_t r)
{
    uint32_t y = (uint32_t)ED_TOOLBAR_H + ED_PAD_Y + r * (uint32_t)ED_CELL_H;
    app_fill(&app, 0, y, app.cw, (uint32_t)ED_CELL_H, WIN98_CLIENT_BG);
    if (r < (uint32_t)ed.used)
        app_text_grid(&app, ED_PAD_X, y, ed.line[r], (uint32_t)ED_COLS, WIN98_TEXT);
}

/* Caret bar: on the column boundary of the cell the next character occupies. */
static void paint_caret(void)
{
    app_fill(&app, ED_PAD_X + (uint32_t)ed.col * (uint32_t)ED_CELL_W,
             (uint32_t)ED_TOOLBAR_H + ED_PAD_Y + (uint32_t)ed.row * (uint32_t)ED_CELL_H, 2u, (uint32_t)ED_CELL_H,
             WIN98_TEXT);
}

static void paint_status(void)
{
    char buf[24];
    uint32_t k = 0, n;
    uint32_t y = app.ch - (uint32_t)ED_STATUS_H;

    app_fill(&app, 0, y, app.cw, (uint32_t)ED_STATUS_H, WIN98_FACE);
    app_fill(&app, 0, y, app.cw, 1u, WIN98_SHADOW);
    buf[k++] = 'L';
    buf[k++] = 'n';
    buf[k++] = ' ';
    k += ui_num_str((uint32_t)ed.row + 1u, buf + k);
    buf[k++] = ',';
    buf[k++] = ' ';
    buf[k++] = 'C';
    buf[k++] = 'o';
    buf[k++] = 'l';
    buf[k++] = ' ';
    k += ui_num_str((uint32_t)ed.col + 1u, buf + k);
    buf[k] = '\0';
    app_text(&app, ED_PAD_X, y + 1u, buf, app.cw, WIN98_TEXT);

    n = ui_num_str(ed_bytes(&ed), buf);
    if (n + 6u < (uint32_t)sizeof(buf))
    {
        static const char noun[] = " bytes";
        uint32_t i = 0, bw;
        while (noun[i] != '\0') /* bound: 6 */
            buf[n++] = noun[i++];
        buf[n] = '\0';
        bw = app_text_w(buf);
        if (app.cw > 6u + bw)
            app_text(&app, app.cw - 6u - bw, y + 1u, buf, app.cw, WIN98_TEXT);
    }
}

static void paint_page(void)
{
    uint32_t r;
    app_fill(&app, 0, (uint32_t)ED_TOOLBAR_H, app.cw,
             app.ch - (uint32_t)ED_TOOLBAR_H - (uint32_t)ED_STATUS_H, WIN98_CLIENT_BG);
    for (r = 0; r < (uint32_t)ED_ROWS; r++) /* bound: ED_ROWS */
        paint_row(r);
    paint_caret();
}

static void paint_all(void)
{
    app_fill(&app, 0, 0, app.cw, (uint32_t)ED_TOOLBAR_H, WIN98_FACE);
    app_fill(&app, 0, (uint32_t)ED_TOOLBAR_H - 1u, app.cw, 1u, WIN98_SHADOW);
    app_button(&app, ED_SAVE_X, ED_SAVE_Y, ED_SAVE_W, ED_SAVE_H, "Save", 1);
    paint_page();
    paint_status();
    update_title();
    app_sync(&app);
}

/* A key or click changed the page: repaint the rows the caret touched and
 * the status line, and flush once. A structural edit (a line appeared or
 * went away) repaints the whole page instead. */
static void repaint_after(int row_a, int row_b, int structural)
{
    if (structural)
        paint_page();
    else
    {
        paint_row((uint32_t)row_a);
        if (row_b != row_a)
            paint_row((uint32_t)row_b);
        paint_caret();
    }
    paint_status();
    update_title();
    app_sync(&app);
}

/* Serialise the page and type it at the shell prompt, one command per line:
 * the first truncates the file, the rest append. One character per console
 * slice (app_type) keeps the console/TTY path from dropping a burst. */
static void save_page(void)
{
    uint32_t off = 0, total = ed_bytes(&ed);
    char cmd[ED_CMD_MAX];

    app_type("\x03"); /* drop any half-typed prompt line first */
    for (;;)          /* bound: total / ED_SAVE_CHUNK + 1 commands */
    {
        const char *verb = off == 0u ? "write -x " : "write -a -x ";
        uint32_t c = 0, n = 0, k;
        for (k = 0; verb[k] != '\0' && c + 1u < (uint32_t)sizeof(cmd); k++) /* bound: 24 */
            cmd[c++] = verb[k];
        for (k = 0; ed_name[k] != '\0' && c + 1u < (uint32_t)sizeof(cmd); k++)
            cmd[c++] = ed_name[k]; /* bound: path length */
        if (c + 1u < (uint32_t)sizeof(cmd))
            cmd[c++] = ' ';
        while (n < ED_SAVE_CHUNK && off < total && c + 2u < (uint32_t)sizeof(cmd)) /* bound: 40 */
        {
            int b = ed_byte(&ed, off, 0);
            off++;
            cmd[c++] = ed_hexdig[(b >> 4) & 0xF];
            cmd[c++] = ed_hexdig[b & 0xF];
            n++;
        }
        cmd[c] = '\0';
        app_type(cmd);
        app_type("\n");
        if (off >= total)
            break;
    }
    ed.dirty = 0u;
    update_title();
    app_sync(&app);
}

/* One key press: 1 when it changed the page. */
static int key_press(uint32_t code, char ch)
{
    int structural = 0, row0 = (int)ed.row;
    uint8_t used = ed.used;

    switch (code)
    {
    case KEY_BACKSPACE:
        (void)ed_backspace(&ed);
        break;
    case KEY_DELETE:
        (void)ed_delete(&ed);
        break;
    case KEY_ENTER:
    case 96u: /* keypad Enter */
        (void)ed_newline(&ed);
        break;
    case KEY_UP:
        ed_up(&ed);
        break;
    case KEY_DOWN:
        ed_down(&ed);
        break;
    case KEY_LEFT:
        ed_left(&ed);
        break;
    case KEY_RIGHT:
        ed_right(&ed);
        break;
    case KEY_HOME:
        ed_home(&ed);
        break;
    case KEY_END:
        ed_end(&ed);
        break;
    default:
        if (ch == '\0')
            return 0;
        (void)ed_insert(&ed, ch);
        break;
    }
    structural = ed.used != used;
    /* A join/delete can change the rows below the caret; repaint from the
     * smaller of the old and new caret row to the last used line. */
    if (structural)
        repaint_after(0, 0, 1);
    else
        repaint_after(row0, (int)ed.row, 0);
    return 1;
}

/* Copy the whole page to the clipboard: lines joined by '\n', no trailing
 * newline, truncated only by the clipboard's own cap. */
static void copy_doc(void)
{
    char buf[GUI_CLIP_MAX + 1];
    uint32_t n = 0, r, c;
    for (r = 0; r < (uint32_t)ed.used && n < (uint32_t)GUI_CLIP_MAX; r++) /* bound: ED_LINES */
    {
        if (r > 0u)
            buf[n++] = '\n';
        for (c = 0; c < ed_len(&ed, r) && n < (uint32_t)GUI_CLIP_MAX; c++) /* bound: ED_LINE_MAX */
            buf[n++] = ed.line[r][c];
    }
    buf[n] = '\0';
    (void)app_clip_set(&app, buf);
}

/* Paste the clipboard at the caret: newlines split lines, printable ASCII
 * inserts, everything else is skipped. Refusals from the model (full page,
 * full line) just stop that character landing, as a fast typist's would. */
static void paste_clip(void)
{
    char buf[GUI_CLIP_MAX + 1];
    int n = app_clip_get(&app, buf, (uint32_t)sizeof(buf));
    int i;
    if (n <= 0)
        return;
    for (i = 0; i < n; i++) /* bound: GUI_CLIP_MAX */
    {
        char c = buf[i];
        if (c == '\n')
            (void)ed_newline(&ed);
        else if (c >= ' ' && c < 0x7F)
            (void)ed_insert(&ed, c);
    }
    repaint_after(0, 0, 1);
}

/* Load readback bytes as the new document: fresh page, lines split on
 * '\n', printable ASCII inserted at the caret (the model refuses what
 * does not fit, exactly as fast typing would). The path becomes the
 * document's name, so Save writes back where it came from. */
static void load_readback(const uint8_t *data, uint32_t len)
{
    uint32_t i, k = 0;
    ed_init(&ed);
    for (i = 0; i < len; i++) /* bound: GUI_FRD_MAX */
    {
        char c = (char)data[i];
        if (c == '\n')
        {
            if (!ed_newline(&ed))
                break;
        }
        else if (c >= ' ' && c < 0x7F)
            (void)ed_insert(&ed, c);
    }
    while (ed_read_path[k] != '\0' && k < (uint32_t)sizeof(ed_name) - 1u)
    {
        ed_name[k] = ed_read_path[k];
        k++;
    }
    ed_name[k] = '\0';
    ed.dirty = 0u;
    paint_all();
    update_title();
}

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
