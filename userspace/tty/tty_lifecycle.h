/*
 * tty_lifecycle.h - service initialization and main dispatch loop.
 *
 * Verbatim split from tty.c; included only by that translation unit.
 * Not standalone: shares TTY state, debug helpers and log policy
 * defined in earlier unity headers.
 */
#ifndef TTY_LIFECYCLE_H
#define TTY_LIFECYCLE_H

/*
 * Initialize TTY service
 */
void tty_init(void)
{
    for (uint32_t i = 0; i < TTY_COUNT; i++)
    {
        tty_state_t *tty = &ttys[i];

        /* Default flags: echo enabled, canonical mode */
        tty->flags = TTY_FLAG_ECHO | TTY_FLAG_CANON;
        tty->owner_tid = 0;

        /* Clear buffers */
        tty->input_head = 0;
        tty->input_tail = 0;
        tty->input_count = 0;
        tty->line_len = 0;
        tty->line_ready = 0;

        /* Associate with console */
        tty->console_id = i;

        /* Clear pending readers */
        tty->pending_count = 0;
        for (uint32_t j = 0; j < TTY_MAX_PENDING_READERS; j++)
        {
            tty->pending_readers[j].reader_tid = 0;
            tty->pending_readers[j].msg_id = 0;
            tty->pending_readers[j].max_len = 0;
        }
    }
}

/*
 * TTY service main loop
 */
void tty_main(void)
{
    dbg_puts("TTY: service starting\n");

    ipc_message_t msg;
    uint32_t sender;

    while (1)
    {
        /* Wait for incoming message */
        int len = ipc_recv(SERVICE_TTY, &msg, sizeof(msg), &sender);

        if (len < 0)
        {
            dbg_putc('E');
            continue;
        }

        /* Dispatch based on message type */
        switch (msg.msg_type)
        {
        case MSG_CONSOLE_INPUT:
            handle_console_input(&msg.console_input);
            break;

        case MSG_APP_OPEN:
            handle_app_open(&msg.app_open, sender);
            break;

        case MSG_APP_READ:
            handle_app_read(&msg.app_read, sender);
            break;

        case MSG_APP_WRITE:
            handle_app_write(&msg.app_write, sender);
            break;

        case MSG_APP_IOCTL:
            handle_app_ioctl(&msg.tty_ioctl, sender);
            break;

        case MSG_PING: {
            /* Liveness probe: acknowledge with a pong so the boot prober
             * can prove this service is running and serving IPC (not just
             * loaded from the initrd). No state is touched. */
            msg_response_t pong = {.msg_type = MSG_PONG, .msg_id = msg.header.msg_id, .status = 0};
            ipc_reply(sender, &pong, sizeof(pong));
            break;
        }

        default:
            break;
        }

        /* 1:1 producer pacing (help-burst loss): yielding once per handled
         * message keeps our forward rate inside the console's drain rate
         * instead of dumping a full backlog into its 32-deep queue at once.
         * Companion pacing lives in ipc_helpers.h tty_write (per-chunk) and
         * console.c (PUTS batching). */
        moonlight_yield();
    }
}

#endif /* TTY_LIFECYCLE_H */
