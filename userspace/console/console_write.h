/*
 * console_write.h - write entry points and character rendering.
 *
 * Verbatim split from console.c; included only by that translation
 * unit. Not standalone: shares console state, paint-run helpers and
 * RPC declarations defined in earlier unity headers.
 */
#ifndef CONSOLE_WRITE_H
#define CONSOLE_WRITE_H

/*
 * Write string to console (with ANSI parsing)
 */
void console_write(console_state_t *cons, const char *data, uint32_t len)
{
    for (uint32_t i = 0; i < len; i++)
    {
        console_putchar(cons, data[i]);
    }
}

/*
 * Write single character to console
 */
void console_putchar(console_state_t *cons, char ch)
{
    /* ANSI escape sequence processing */
    if (cons->ansi_state > 0)
    {
        console_process_ansi(cons, ch);
        return;
    }

    /* Handle control characters */
    if (ch == '\n')
    {
        cons->cursor_x = 0;
        cons->cursor_y++;
        if (cons->cursor_y >= CONSOLE_HEIGHT)
        {
            console_scroll_up(cons, 1);
            cons->cursor_y = CONSOLE_HEIGHT - 1;
        }
        return;
    }
    else if (ch == '\r')
    {
        cons->cursor_x = 0;
        return;
    }
    else if (ch == '\b')
    {
        if (cons->cursor_x > 0)
            cons->cursor_x--;
        return;
    }
    else if (ch == '\t')
    {
        cons->cursor_x = (cons->cursor_x + 8) & ~7;
        if (cons->cursor_x >= CONSOLE_WIDTH)
        {
            cons->cursor_x = 0;
            cons->cursor_y++;
            /* Same scroll discipline as \n/wrap: tab at bottom must
             * scroll, not run cursor_y out of bounds (OOB cells write
             * corrupts state and overwrites visible rows). Ref: BusyBox
             * ash tab handling advances to next tab stop with wrap. */
            if (cons->cursor_y >= CONSOLE_HEIGHT)
            {
                console_scroll_up(cons, 1);
                cons->cursor_y = CONSOLE_HEIGHT - 1;
            }
        }
        return;
    }
    else if (ch == 0x1B)
    { /* ESC - start ANSI sequence (flush: colors may change) */
        console_flush_run(cons);
        cons->ansi_state = 1;
        return;
    }

    /* Printable character: store the cell, accumulate the paint run (one
     * PUTS per same-row/same-color run, up to 16 cells). Post-advance rows
     * flush lazily on the next char or at chunk end; scroll paths flush
     * explicitly since coords go stale. */
    if (ch >= 0x20 && ch <= 0x7E)
    {
        cons->cells[cons->cursor_y][cons->cursor_x].ch = ch;
        cons->cells[cons->cursor_y][cons->cursor_x].fg = cons->fg_color;
        cons->cells[cons->cursor_y][cons->cursor_x].bg = cons->bg_color;
        cons->cells[cons->cursor_y][cons->cursor_x].attr = cons->attr;

        console_run_put(cons, cons->cursor_x, cons->cursor_y, ch, cons->fg_color, cons->bg_color, cons->attr);

        /* Advance cursor */
        cons->cursor_x++;
        if (cons->cursor_x >= CONSOLE_WIDTH)
        {
            cons->cursor_x = 0;
            cons->cursor_y++;
            if (cons->cursor_y >= CONSOLE_HEIGHT)
            {
                console_scroll_up(cons, 1);
                cons->cursor_y = CONSOLE_HEIGHT - 1;
            }
        }
    }
}

#endif /* CONSOLE_WRITE_H */
