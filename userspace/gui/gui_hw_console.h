/*
 * gui_hw_console.h - console window rendering and readback shadow grid.
 *
 * Verbatim split from gui_hw.c; included only by gui_hw.c in the display
 * server's single-TU build. Not standalone: it relies on types, globals
 * and static helpers defined above the include site in gui_hw.c.
 */
#ifndef GUI_HW_CONSOLE_H
#define GUI_HW_CONSOLE_H

/* ---- console window (S4e) ---------------------------------------------- *
 * The console service paints an 80x25 grid into a box the display server
 * owns (services/ipc_protocol.h); this server frames that box with the
 * same 98 chrome as every window. Every console RPC below is translated
 * from box coordinates into
 * screen pixels here and clipped to the client box, so no console message
 * can paint over the desktop, the frame or the taskbar.
 *
 * con_bg follows the last console FILL: it is the colour the console clears
 * to, so cursor erases and scrolled-in rows match instead of guessing. */
static uint32_t con_bg = 0x000000u;

/* ---- file readback capture ---------------------------------------------- *
 * The display server renders every console glyph, so a file read can be
 * observed in that stream: FILE_READ types `cat -x <path>` (the shell's
 * hex mode between MOONREAD markers, gui/readback.h) and this state
 * watches the shadow grid below for the end marker. Rows the terminal
 * scrolls off the top during a capture are kept in frd_hist (row-stride
 * CONSOLE_GRID_COLS) so a long hex dump still parses whole. The capture
 * times out after a few tray-clock ticks (the loop's 1 Hz wake), so a
 * wedged shell can never hang the requesting app's event. */
static void gui_send_event(unsigned long tid, uint32_t tag, uint32_t a,
                           uint32_t b, uint32_t c);
static char con_grid[CONSOLE_GRID_ROWS][CONSOLE_GRID_COLS];
#define FRD_HIST_ROWS 80u
static char frd_hist[FRD_HIST_ROWS][CONSOLE_GRID_COLS];
static uint8_t frd_buf[GUI_FRD_MAX];
static uint32_t frd_len;
static int frd_active;
static uint32_t frd_hist_rows;
static uint32_t frd_ticks;
static uint32_t frd_win;
static unsigned long frd_owner;

static void frd_finish(uint32_t result)
{
    unsigned long owner = frd_owner;
    uint32_t win = frd_win;
    frd_active = 0;
    if (result != GUI_READ_OK)
        frd_len = 0u;
    if (owner != 0u)
        gui_send_event(owner, GUI_EV_FILEREAD, win, result, frd_len);
}

/* The end marker just landed in the grid: snapshot the live grid after
 * the scrolled-off history and let the parser decode the lot. */
static void frd_scan_finish(void)
{
    uint32_t r, c;
    for (r = 0; r < (uint32_t)CONSOLE_GRID_ROWS && frd_hist_rows < FRD_HIST_ROWS; r++)
    {
        for (c = 0; c < (uint32_t)CONSOLE_GRID_COLS; c++) /* bound: COLS */
            frd_hist[frd_hist_rows][c] = con_grid[r][c];
        frd_hist_rows++;
    }
    {
        int rc = rb_scan(&frd_hist[0][0], frd_hist_rows, (uint32_t)CONSOLE_GRID_COLS,
                         frd_buf, (uint32_t)GUI_FRD_MAX, &frd_len);
        if (rc == 1)
            frd_finish(GUI_READ_OK);
        else if (rc == 0)
            frd_finish(GUI_READ_ERR);
        /* rc < 0 with an end marker present means the decode itself was
         * malformed (odd nibble / over cap): report the error, not a hang. */
        else
            frd_finish(GUI_READ_ERR);
    }
}

/* One tray-clock tick (1 Hz): a capture older than a few ticks failed. */
static void frd_tick(void)
{
    if (frd_active && ++frd_ticks > 4u)
        frd_finish(GUI_READ_ERR);
}

static inline int con_cell_ok(uint32_t col, uint32_t row)
{
    return col < (uint32_t)CONSOLE_GRID_COLS && row < (uint32_t)CONSOLE_GRID_ROWS;
}

static inline uint32_t con_px_x(uint32_t col)
{
    return (uint32_t)col * (uint32_t)FONT_W;
}

static inline uint32_t con_px_y(uint32_t row)
{
    return (uint32_t)row * (uint32_t)FONT_H;
}

/* Fill inside the client box: clamp to the box, then one unchecked fill. */
static void con_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t rgb)
{
    uint32_t x1, y1;
    if (x >= (uint32_t)CONSOLE_PX_W || y >= (uint32_t)CONSOLE_PX_H)
        return;
    x1 = x + w;
    y1 = y + h;
    if (x1 > (uint32_t)CONSOLE_PX_W || x1 < x)
        x1 = (uint32_t)CONSOLE_PX_W;
    if (y1 > (uint32_t)CONSOLE_PX_H || y1 < y)
        y1 = (uint32_t)CONSOLE_PX_H;
    if (x1 <= x || y1 <= y)
        return;
    /* The console client is a pool surface like every window's (id 9):
     * writes land in the surface, never the desktop, and frame_dirty
     * recomposites the window over the desktop. Clamping above is to the
     * 640x400 text grid; surf_fill_rect clips again to the live surface,
     * which a shrink may have made smaller than the grid. */
    if (surf_pool_live(&surf_pool, WM_CONSOLE_ID))
        surf_fill_rect(WM_CONSOLE_ID, x, y, x1 - x, y1 - y, rgb);
    /* Shadow grid (readback capture): a fill blanks the cells it covers. */
    {
        uint32_t cx0 = x / FONT_W, cy0 = y / FONT_H;
        uint32_t cx1 = (x1 - 1u) / FONT_W, cy1 = (y1 - 1u) / FONT_H;
        uint32_t cx, cy;
        if (cx1 >= (uint32_t)CONSOLE_GRID_COLS)
            cx1 = (uint32_t)CONSOLE_GRID_COLS - 1u;
        if (cy1 >= (uint32_t)CONSOLE_GRID_ROWS)
            cy1 = (uint32_t)CONSOLE_GRID_ROWS - 1u;
        for (cy = cy0; cy <= cy1; cy++) /* bound: GRID_ROWS */
            for (cx = cx0; cx <= cx1; cx++) /* bound: GRID_COLS */
                con_grid[cy][cx] = ' ';
    }
}

/* Scroll the box up by n text rows in one pass (destination rows are above
 * source rows, so the forward copy is memmove-safe), then clear the rows
 * that scrolled in. Rows outside the box — desktop, frame, taskbar — are
 * never touched, where the old version scrolled the whole framebuffer. */
static void con_scroll_n(uint32_t n)
{
    uint32_t shift, rows, r, c;
    if (n == 0u)
        return;
    if (n > (uint32_t)CONSOLE_GRID_ROWS)
        n = (uint32_t)CONSOLE_GRID_ROWS;
    shift = n * (uint32_t)FONT_H;
    rows = (uint32_t)CONSOLE_PX_H - shift;
    {
        uint32_t *base = surf_base(WM_CONSOLE_ID);
        uint32_t st = surf_stride(WM_CONSOLE_ID);
        if (base && st >= (uint32_t)CONSOLE_PX_W)
        {
            for (r = 0; r < rows; r++) /* bound: 400 */
            {
                uint32_t *dst = &base[r * st];
                const uint32_t *src = &base[(r + shift) * st];
                for (c = 0; c < (uint32_t)CONSOLE_PX_W; c++) /* bound: 640 */
                    dst[c] = src[c];
            }
        }
    }
    con_fill(0, rows, (uint32_t)CONSOLE_PX_W, shift, con_bg);
    /* Shadow grid: rows scrolled off the top are kept for a running
     * readback capture, the rest shift up with the pixels. */
    {
        uint32_t k, q;
        if (frd_active)
            for (k = 0; k < n && frd_hist_rows < FRD_HIST_ROWS; k++)
            {
                for (q = 0; q < (uint32_t)CONSOLE_GRID_COLS; q++) /* bound: COLS */
                    frd_hist[frd_hist_rows][q] = con_grid[k][q];
                frd_hist_rows++;
            }
        for (k = 0; k + n < (uint32_t)CONSOLE_GRID_ROWS; k++) /* bound: GRID_ROWS */
            for (q = 0; q < (uint32_t)CONSOLE_GRID_COLS; q++) /* bound: COLS */
                con_grid[k][q] = con_grid[k + n][q];
        for (; k < (uint32_t)CONSOLE_GRID_ROWS; k++)
            for (q = 0; q < (uint32_t)CONSOLE_GRID_COLS; q++) /* bound: COLS */
                con_grid[k][q] = ' ';
    }
    frame_dirty = 1;
}

/* One console cell. The cell is bounds-checked once here, so glyph_at's
 * inner loops stay unchecked. The glyph lands in the console surface;
 * frame_dirty (not fb_damage) is the present trigger now that the
 * terminal is a composited window, not a desktop rectangle. */
static void con_glyph(char c, uint32_t col, uint32_t row, uint32_t fg, uint32_t bg)
{
    uint32_t *base;
    uint32_t st;
    if (!con_cell_ok(col, row))
        return;
    base = surf_base(WM_CONSOLE_ID);
    st = surf_stride(WM_CONSOLE_ID);
    if (!base || st == 0u)
        return;
    glyph_at(base, st, con_px_x(col), con_px_y(row), c, fg, bg);
    if (col < (uint32_t)CONSOLE_GRID_COLS && row < (uint32_t)CONSOLE_GRID_ROWS)
        con_grid[row][col] = c;
    if (frd_active && row < (uint32_t)CONSOLE_GRID_ROWS &&
        rb_row_contains(con_grid[row], (uint32_t)CONSOLE_GRID_COLS, RB_END))
        frd_scan_finish();
    frame_dirty = 1;
}

/* Positioned cursor for console CURSOR RPCs (cell coords). Tracks the last
 * position so the old 2px underline is erased first: without that every
 * newline leaves a white ghost. Erase paints the console's own bg. */
static uint32_t last_cur_x = 0xFFFFFFFFu;
static uint32_t last_cur_y = 0xFFFFFFFFu;

static void con_cursor_erase(void)
{
    uint32_t x0, y0, x;
    uint32_t *base;
    uint32_t st;
    if (last_cur_x == 0xFFFFFFFFu)
        return;
    if (!con_cell_ok(last_cur_x, last_cur_y))
    {
        last_cur_x = 0xFFFFFFFFu;
        return;
    }
    base = surf_base(WM_CONSOLE_ID);
    st = surf_stride(WM_CONSOLE_ID);
    if (!base || st == 0u)
    {
        last_cur_x = 0xFFFFFFFFu;
        return;
    }
    x0 = con_px_x(last_cur_x);
    y0 = con_px_y(last_cur_y) + (uint32_t)FONT_H - 2u;
    for (x = 0; x < (uint32_t)FONT_W; x++) /* bound: 8 */
    {
        base[y0 * st + x0 + x] = 0xFF000000u | con_bg;
        base[(y0 + 1u) * st + x0 + x] = 0xFF000000u | con_bg;
    }
    frame_dirty = 1;
    last_cur_x = 0xFFFFFFFFu;
}

static void con_cursor_at(uint32_t col, uint32_t row)
{
    uint32_t x0, y0, x;
    uint32_t *base;
    uint32_t st;
    if (!con_cell_ok(col, row))
        return;
    con_cursor_erase();
    base = surf_base(WM_CONSOLE_ID);
    st = surf_stride(WM_CONSOLE_ID);
    if (!base || st == 0u)
        return;
    x0 = con_px_x(col);
    y0 = con_px_y(row) + (uint32_t)FONT_H - 2u;
    for (x = 0; x < (uint32_t)FONT_W; x++) /* bound: 8 */
    {
        base[y0 * st + x0 + x] = 0xFFFFFFFFu;
        base[(y0 + 1u) * st + x0 + x] = 0xFFFFFFFFu;
    }
    frame_dirty = 1;
    last_cur_x = col;
    last_cur_y = row;
}

#endif /* GUI_HW_CONSOLE_H */
