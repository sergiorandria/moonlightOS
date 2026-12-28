/*
 * editor_paint.h - title, page, status and caret painting.
 *
 * Verbatim split from apps/editor/main.c; included only by main.c
 * in the app single-TU build. Not standalone: shares editor state,
 * model helpers and painting helpers defined in earlier headers.
 */
#ifndef APPS_EDITOR_PAINT_H
#define APPS_EDITOR_PAINT_H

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

#endif /* APPS_EDITOR_PAINT_H */
