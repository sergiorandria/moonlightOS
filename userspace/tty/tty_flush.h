/*
 * tty_flush.h - deferred reply flushing to blocked readers.
 *
 * Verbatim split from tty.c; included only by that translation unit.
 * Not standalone: shares TTY state, debug helpers and log policy
 * defined in earlier unity headers.
 */
#ifndef TTY_FLUSH_H
#define TTY_FLUSH_H

/*
 * Flush pending blocked read requests.
 * Called after a line becomes available; sends deferred replies to every
 * reader in pending_readers[].
 */
void tty_flush_pending_readers(tty_state_t *tty)
{
    uint32_t i = 0;
    while (i < tty->pending_count)
    {
        tty_pending_read_t *pr = &tty->pending_readers[i];
        if (pr->reader_tid == 0)
        {
            i++;
            continue;
        }

        /* Check if data is available for this reader */
        int have_data = 0;
        if (tty->flags & TTY_FLAG_CANON)
        {
            have_data = tty->line_ready && (tty->input_count > 0);
        }
        else
        {
            have_data = (tty->input_count > 0);
        }

        if (!have_data)
        {
            i++;
            continue;
        }

        /* Build and send the reply */
        msg_app_read_resp_t resp;
        resp.msg_type = MSG_ACK;
        resp.msg_id = pr->msg_id;

        if (tty->flags & TTY_FLAG_CANON)
        {
            resp.len = (uint32_t)tty_read_line(tty, resp.data, pr->max_len);
        }
        else
        {
            resp.len = (uint32_t)tty_read_raw(tty, resp.data, pr->max_len);
        }

        dbg_puts("TTY: waking reader tid=");
        dbg_putc('0' + (pr->reader_tid % 10));
        dbg_puts(", len=");
        dbg_putc('0' + (resp.len % 10));
        dbg_putc('\n');

        ipc_reply(pr->reader_tid, &resp, sizeof(resp));

        /* Remove from pending list (compact) */
        pr->reader_tid = 0;
        /* Shift remaining entries down */
        for (uint32_t j = i; j + 1 < tty->pending_count; j++)
        {
            tty->pending_readers[j] = tty->pending_readers[j + 1];
        }
        tty->pending_readers[tty->pending_count - 1].reader_tid = 0;
        tty->pending_count--;
        /* Don't advance i: slot[i] is now the next entry */
    }
}

#endif /* TTY_FLUSH_H */
