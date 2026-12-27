/*
 * console_render.h - full repaint and cursor update.
 *
 * Verbatim split from console.c; included only by that translation
 * unit. Not standalone: shares console state, paint-run helpers and
 * RPC declarations defined in earlier unity headers.
 */
#ifndef CONSOLE_RENDER_H
#define CONSOLE_RENDER_H

/*
 * Render entire console to GUI
 */
void console_render_all(console_state_t *cons)
{
    /* A switch-time repaint from cells (7500 PUTCs) is the same burst
     * disease as help output: repaint row by row with PUTS runs. */
    cons->prun_active = 0;
    cons->prun_len = 0;

    /* Clear the client box first (the display server paints the frame and
     * the desktop around it). */
    console_send_fill(0, 0, CONSOLE_PX_W, CONSOLE_PX_H, vga_palette[cons->bg_color & 0xF]);

    /* Repaint all cells, one PUTS run per same-color row segment.
     * Trailing blank runs are skipped: the FILL above already cleared to
     * cons->bg_color, so repainting spaces over it is pure queue pressure
     * (a blank 80x25 screen costs zero PUTS, not ~375). Only trailing
     * blanks are skipped — a blank run is never skipped on the live path,
     * where pixel state is only guaranteed by painting. */
    for (uint32_t y = 0; y < CONSOLE_HEIGHT; y++)
    {
        uint32_t last = 0;
        uint32_t x;
        for (x = 0; x < CONSOLE_WIDTH; x++)
        {
            console_cell_t *cell = &cons->cells[y][x];
            if (cell->ch != ' ' || cell->bg != (cons->bg_color & 0xF))
                last = x + 1;
        }
        for (x = 0; x < last; x++)
        {
            console_cell_t *cell = &cons->cells[y][x];
            console_run_put(cons, x, y, (char)cell->ch, cell->fg, cell->bg, cell->attr);
        }
        console_flush_run(cons);
        /* Paced repaint: ~500 PUTS at once would pin the GUI queue the
         * same way help output did pre-batching. */
        moonlight_yield();
    }
    console_flush_run(cons);

    console_update_cursor(cons);
}

/*
 * Update cursor position in GUI
 */
void console_update_cursor(console_state_t *cons)
{
    console_send_cursor(cons->cursor_x, cons->cursor_y, cons->cursor_visible);
}

#endif /* CONSOLE_RENDER_H */
