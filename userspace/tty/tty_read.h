/*
 * tty_read.h - canonical line and raw ring reads.
 *
 * Verbatim split from tty.c; included only by that translation unit.
 * Not standalone: shares TTY state, debug helpers and log policy
 * defined in earlier unity headers.
 */
#ifndef TTY_READ_H
#define TTY_READ_H

/*
 * Read line from TTY (canonical mode).
 * Returns 0 if no line ready (shouldn't happen after flush, but safe).
 */
int tty_read_line(tty_state_t *tty, char *buf, uint32_t max_len)
{
    if (!tty->line_ready)
    {
        return 0;
    }

    uint32_t count = 0;
    while (count < max_len && tty->input_count > 0)
    {
        char ch = tty->input_buf[tty->input_tail];
        tty->input_tail = (tty->input_tail + 1) % TTY_INPUT_BUF_SIZE;
        tty->input_count--;

        buf[count++] = ch;

        if (ch == '\n')
        {
            break;
        }
    }

    /* Reset line_ready once the buffer is drained */
    if (tty->input_count == 0)
    {
        tty->line_ready = 0;
    }

    return (int)count;
}

/*
 * Read raw characters from TTY (raw mode)
 */
int tty_read_raw(tty_state_t *tty, char *buf, uint32_t max_len)
{
    uint32_t count = 0;

    while (count < max_len && tty->input_count > 0)
    {
        buf[count++] = tty->input_buf[tty->input_tail];
        tty->input_tail = (tty->input_tail + 1) % TTY_INPUT_BUF_SIZE;
        tty->input_count--;
    }

    return (int)count;
}

#endif /* TTY_READ_H */
