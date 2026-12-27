/*
 * tty_input.h - line discipline input, backspace and enter processing.
 *
 * Verbatim split from tty.c; included only by that translation unit.
 * Not standalone: shares TTY state, debug helpers and log policy
 * defined in earlier unity headers.
 */
#ifndef TTY_INPUT_H
#define TTY_INPUT_H

/*
 * Process input character (with line discipline)
 */
void tty_input_char(tty_state_t *tty, char ch)
{
    /* Raw mode: buffer directly, no processing */
    if (tty->flags & TTY_FLAG_RAW)
    {
        if (tty->input_count < TTY_INPUT_BUF_SIZE)
        {
            tty->input_buf[tty->input_head] = ch;
            tty->input_head = (tty->input_head + 1) % TTY_INPUT_BUF_SIZE;
            tty->input_count++;
        }
        /* Flush any pending raw readers immediately */
        tty_flush_pending_readers(tty);
        return;
    }

    /* Canonical mode: line editing */
    if (ch == CHAR_CTRL_C)
    {
        tty_output_string(tty, "^C\n", 3);
        tty->line_len = 0;
        return;
    }

    if (ch == CHAR_CTRL_D)
    {
        if (tty->line_len == 0)
        {
            /* EOF: mark line ready and flush readers with empty line */
            tty->line_ready = 1;
            tty_flush_pending_readers(tty);
        }
        return;
    }

    if (ch == CHAR_BACKSPACE || ch == CHAR_DELETE)
    {
        tty_process_backspace(tty);
        return;
    }

    if (ch == CHAR_CR || ch == CHAR_LF)
    {
        tty_process_enter(tty);
        return;
    }

    /* Regular character: add to line buffer */
    if (tty->line_len < TTY_LINE_BUF_SIZE - 1)
    {
        tty->line_buf[tty->line_len++] = ch;

        /* Echo character if enabled */
        if (tty->flags & TTY_FLAG_ECHO)
        {
            tty_output_char(tty, ch);
        }
    }
}

/*
 * Process backspace
 */
void tty_process_backspace(tty_state_t *tty)
{
    if (tty->line_len > 0)
    {
        tty->line_len--;

        /* Echo backspace sequence: BS + space + BS */
        if (tty->flags & TTY_FLAG_ECHO)
        {
            tty_output_string(tty, "\b \b", 3);
        }
    }
}

/*
 * Process Enter key (line complete).
 * Copies line to input ring, marks line_ready, and flushes pending readers.
 */
void tty_process_enter(tty_state_t *tty)
{
    /* Echo newline */
    if (tty->flags & TTY_FLAG_ECHO)
    {
        tty_output_string(tty, "\n", 1);
    }

    /* Copy line to input ring buffer */
    for (uint32_t i = 0; i < tty->line_len && tty->input_count < TTY_INPUT_BUF_SIZE; i++)
    {
        tty->input_buf[tty->input_head] = tty->line_buf[i];
        tty->input_head = (tty->input_head + 1) % TTY_INPUT_BUF_SIZE;
        tty->input_count++;
    }

    /* Add newline to input ring buffer */
    if (tty->input_count < TTY_INPUT_BUF_SIZE)
    {
        tty->input_buf[tty->input_head] = '\n';
        tty->input_head = (tty->input_head + 1) % TTY_INPUT_BUF_SIZE;
        tty->input_count++;
    }

    /* Mark line as ready */
    tty->line_ready = 1;
    tty->line_len = 0;

    u_log_dbg("TTY: line ready\n");

    /* Wake any readers that were waiting for this line */
    tty_flush_pending_readers(tty);
}

#endif /* TTY_INPUT_H */
