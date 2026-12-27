/*
 * console_lifecycle.h - service initialization and main dispatch loop.
 *
 * Verbatim split from console.c; included only by that translation
 * unit. Not standalone: shares console state, paint-run helpers and
 * RPC declarations defined in earlier unity headers.
 */
#ifndef CONSOLE_LIFECYCLE_H
#define CONSOLE_LIFECYCLE_H

/*
 * Initialize console service
 */
void console_init(void)
{
    /* Initialize all consoles */
    for (uint32_t i = 0; i < CONSOLE_COUNT; i++)
    {
        console_state_t *cons = &consoles[i];

        /* Clear screen buffer */
        for (uint32_t y = 0; y < CONSOLE_HEIGHT; y++)
        {
            for (uint32_t x = 0; x < CONSOLE_WIDTH; x++)
            {
                cons->cells[y][x].ch = ' ';
                cons->cells[y][x].fg = COLOR_WHITE;
                cons->cells[y][x].bg = COLOR_BLACK;
                cons->cells[y][x].attr = 0;
            }
        }

        /* Initialize cursor and colors */
        cons->cursor_x = 0;
        cons->cursor_y = 0;
        cons->cursor_visible = 1;
        cons->fg_color = COLOR_WHITE;
        cons->bg_color = COLOR_BLACK;
        cons->attr = 0;

        /* Scroll region = entire screen */
        cons->scroll_top = 0;
        cons->scroll_bottom = CONSOLE_HEIGHT - 1;

        /* ANSI parser reset */
        cons->ansi_state = 0;
        cons->ansi_param_count = 0;

        /* Boot log (console 0 only) */
        cons->boot_log_len = 0;
    }

    /* Clear GUI framebuffer */
    console_clear(&consoles[0]);
    console_render_all(&consoles[0]);
}

/*
 * Console service main loop
 */
void console_main(void)
{
    ipc_message_t msg;
    uint32_t sender;

    while (1)
    {
        /* Wait for incoming message */
        int len = ipc_recv(SERVICE_CONSOLE, &msg, sizeof(msg), &sender);
        if (len < 0)
            continue;

        /* Dispatch based on message type */
        switch (msg.msg_type)
        {
        case MSG_GUI_KEY_EVENT:
            handle_gui_key_event(&msg.key_event);
            break;

        case MSG_GUI_MOUSE_EVENT:
            handle_gui_mouse_event(&msg.mouse_event);
            break;

        case MSG_TTY_WRITE:
            handle_tty_write(&msg.tty_write);
            break;

        case MSG_KERNEL_BOOT_LOG:
            handle_kernel_boot_log(&msg.kernel_boot_log);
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
            /* Unknown message - ignore */
            break;
        }

        /* 1:1 consumer pacing (help-burst loss): one yield per handled
         * message keeps our PUTS emission inside the GUI's MMIO-bound
         * drain rate. Without it this loop burst-drains a full backlog
         * into the 32-deep GUI queue in one slice and the tail drops.
         * Companion pacing: shell/TTY yield per chunk (producers). */
        moonlight_yield();
    }
}

#endif /* CONSOLE_LIFECYCLE_H */
