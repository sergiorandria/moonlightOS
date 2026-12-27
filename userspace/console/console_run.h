/*
 * console_run.h - pending paint-run batching and flush.
 *
 * Verbatim split from console.c; included only by that translation
 * unit. Not standalone: shares console state, paint-run helpers and
 * RPC declarations defined in earlier unity headers.
 */
#ifndef CONSOLE_RUN_H
#define CONSOLE_RUN_H

/* Flush the pending paint run as one MSG_CONSOLE_PUTS (active console
 * only; inactive consoles repaint from cells on switch). Always resets
 * the run: cells already hold the truth. Bold is pre-resolved to a
 * bright palette index (same rule the old per-cell path used) so the GUI stays a
 * dumb painter. The GUI draws the cursor at the run end, so no separate
 * CURSOR RPC is needed on the hot path. */
static void console_flush_run(console_state_t *cons)
{
    if (cons->prun_active && cons->prun_len > 0 && cons == &consoles[active_console])
    {
        uint32_t fgi = cons->prun_fg;
        uint32_t pal;
        if (cons->prun_attr & ATTR_BOLD)
            fgi = (fgi & 0x7u) | (uint32_t)COLOR_BRIGHT;
        pal = (fgi & 0xFu) | (((uint32_t)cons->prun_bg & 0xFu) << 4);
        console_send_puts(cons->prun_x, cons->prun_y, pal, cons->prun_data, cons->prun_len);
        cons->puts_sent++;
    }
    cons->prun_active = 0;
    cons->prun_len = 0;
}

/* Accumulate one cell into the pending run, flushing first on any run
 * break (new row, colors/attr change, run full). */
static void console_run_put(console_state_t *cons, uint32_t x, uint32_t y, char ch, uint8_t fg, uint8_t bg,
                            uint8_t attr)
{
    if (!(cons->prun_active && cons->prun_len < 16 && cons->prun_x + (uint32_t)cons->prun_len == x &&
          cons->prun_y == y && cons->prun_fg == fg && cons->prun_bg == bg && cons->prun_attr == attr))
    {
        console_flush_run(cons);
        cons->prun_active = 1;
        cons->prun_x = x;
        cons->prun_y = y;
        cons->prun_fg = fg;
        cons->prun_bg = bg;
        cons->prun_attr = attr;
        cons->prun_len = 0;
    }
    cons->prun_data[cons->prun_len++] = ch;
}

#endif /* CONSOLE_RUN_H */
