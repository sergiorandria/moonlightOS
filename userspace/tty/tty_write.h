/*
 * tty_write.h - console write message builders.
 *
 * Verbatim split from tty.c; included only by that translation unit.
 * Not standalone: shares TTY state, debug helpers and log policy
 * defined in earlier unity headers.
 */
#ifndef TTY_WRITE_H
#define TTY_WRITE_H

/*
 * Output single character to console
 */
void tty_output_char(tty_state_t *tty, char ch)
{
    msg_tty_write_t msg = {
        .msg_type = MSG_TTY_WRITE,
        .tty_id = tty->console_id,
        .len = 1,
    };
    msg.data[0] = ch;

    ipc_send_async(SERVICE_CONSOLE, &msg, sizeof(msg));
}

/*
 * Output string to console
 */
void tty_output_string(tty_state_t *tty, const char *str, uint32_t len)
{
    uint32_t sent = 0;
    while (sent < len)
    {
        msg_tty_write_t msg = {
            .msg_type = MSG_TTY_WRITE,
            .tty_id = tty->console_id,
            .len = 0,
        };

        while (msg.len < TTY_BUF_SIZE && sent < len)
        {
            msg.data[msg.len++] = str[sent++];
        }

        ipc_send_async(SERVICE_CONSOLE, &msg, sizeof(msg));
    }
}

#endif /* TTY_WRITE_H */
