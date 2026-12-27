/*
 * console_screen.h - clear and scroll operations.
 *
 * Verbatim split from console.c; included only by that translation
 * unit. Not standalone: shares console state, paint-run helpers and
 * RPC declarations defined in earlier unity headers.
 */
#ifndef CONSOLE_SCREEN_H
#define CONSOLE_SCREEN_H

/*
 * Clear console
 */
void console_clear(console_state_t *cons)
{
    /* Discard (do not flush) any pending run: cells are blanked below, so
     * painting the stale run after the FILL would resurrect text. */
    cons->prun_active = 0;
    cons->prun_len = 0;
    for (uint32_t y = 0; y < CONSOLE_HEIGHT; y++)
    {
        for (uint32_t x = 0; x < CONSOLE_WIDTH; x++)
        {
            cons->cells[y][x].ch = ' ';
            cons->cells[y][x].fg = cons->fg_color;
            cons->cells[y][x].bg = cons->bg_color;
            cons->cells[y][x].attr = 0;
        }
    }
    cons->cursor_x = 0;
    cons->cursor_y = 0;

    if (cons == &consoles[active_console])
    {
        /* Preserve background: FILL the console's own client box with its
         * current bg (default BLACK, the Luna console) instead of CLEAR.
         * Ref: Linux fbcon clear uses current bg; BusyBox clear keeps
         * attributes. This fixes "clear resets background". */
        console_send_fill(0, 0, CONSOLE_PX_W, CONSOLE_PX_H, vga_palette[cons->bg_color & 0xF]);
    }
}
/*
 * Scroll console up by N lines
 */
void console_scroll_up(console_state_t *cons, uint32_t lines)
{
    if (lines == 0)
        return;
    /* Flush first: cells move below, so pending run coords go stale. */
    console_flush_run(cons);
    if (lines > CONSOLE_HEIGHT)
        lines = CONSOLE_HEIGHT;
    /* Move lines up: flat single pass over (HEIGHT-lines)*WIDTH cells.
     * dest < src, forward copy is memmove-safe. Ref: BusyBox scrolling
     * text buffer; single loop replaces nested row/col branches. */
    {
        uint32_t move_cells = (CONSOLE_HEIGHT - lines) * (uint32_t)CONSOLE_WIDTH;
        uint32_t stride = lines * (uint32_t)CONSOLE_WIDTH;
        console_cell_t *flat = &cons->cells[0][0];
        uint32_t i;
        for (i = 0; i < move_cells; i++) /* bound: 2000 */
            flat[i] = flat[i + stride];
    }

    /* Clear bottom lines: flat single pass over lines*WIDTH cells. */
    {
        uint32_t base = (CONSOLE_HEIGHT - lines) * (uint32_t)CONSOLE_WIDTH;
        uint32_t total = lines * (uint32_t)CONSOLE_WIDTH;
        console_cell_t *flat = &cons->cells[0][0];
        uint32_t i;
        for (i = 0; i < total; i++) /* bound: 2000 */
        {
            flat[base + i].ch = ' ';
            flat[base + i].fg = cons->fg_color;
            flat[base + i].bg = cons->bg_color;
            flat[base + i].attr = 0;
        }
    }

    if (cons == &consoles[active_console])
    {
        /* Single RPC, not a 2000-cell repaint (queue is 32 deep). */
        (void)console_send_scroll(lines);
    }
}

#endif /* CONSOLE_SCREEN_H */
