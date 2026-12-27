/*
 * console_rpc.h - GUI input, TTY write and boot-log handlers.
 *
 * Verbatim split from console.c; included only by that translation
 * unit. Not standalone: shares console state, paint-run helpers and
 * RPC declarations defined in earlier unity headers.
 */
#ifndef CONSOLE_RPC_H
#define CONSOLE_RPC_H

/*
 * Handle keyboard event from GUI
 */
static void handle_gui_key_event(const msg_key_event_t *msg)
{
    if (!msg->pressed)
        return; /* Only process key down events */

    /* Check for console switch (Alt+F1 through Alt+F12) */
    if (msg->modifiers & KEY_MOD_ALT)
    {
        if (msg->keycode >= 0x3B && msg->keycode <= 0x46)
        { /* F1-F12 */
            uint32_t new_console = msg->keycode - 0x3B;
            /* Fail closed: CONSOLE_COUNT is 1, so consoles[1..] do not
             * exist — switching there reads OOB and faults the console
             * thread (dead UI + dead input). Ignore out-of-range targets. */
            if (new_console >= (uint32_t)CONSOLE_COUNT)
                return;
            if (new_console != active_console)
            {
                active_console = new_console;
                console_render_all(&consoles[active_console]);
            }
            return;
        }
    }

    /* Forward ASCII input to TTY service */
    if (msg->ascii > 0)
    {
        msg_console_input_t input = {
            .msg_type = MSG_CONSOLE_INPUT,
            .tty_id = active_console,
            .len = 1,
        };
        input.data[0] = (char)msg->ascii;
        ipc_send_async(SERVICE_TTY, &input, sizeof(input));
    }
}

/*
 * Handle mouse event from GUI (currently unused by console)
 */
static void handle_gui_mouse_event(const msg_mouse_event_t *msg)
{
    /* Mouse events can be used for selection/copy-paste in future */
    (void)msg;
}

/*
 * Handle write request from TTY
 */
static void handle_tty_write(const msg_tty_write_t *msg)
{
    if (msg->tty_id >= CONSOLE_COUNT)
        return;

    console_state_t *cons = &consoles[msg->tty_id];
    uint32_t len = ipc_payload_len(msg->len, sizeof(msg->data));

    /* Serial mirror: the console renders to the GUI framebuffer, so a user
     * typing on the serial (or local VT) console would otherwise see kernel
     * debug lines only and no prompt, no echo, no command output. Mirror the
     * active console's byte stream to the UART (V2_PUTC, the same polled path
     * the shell's diagnostic markers use) so the console they type into is
     * also the console they read. Inactive consoles stay framebuffer-only.
     * Target-only: host unit tests link this TU without the rv64 ecall path. */
#ifdef __riscv
    if (msg->tty_id == active_console)
    {
        for (uint32_t i = 0; i < len; i++)
            (void)moonlight_putc(msg->data[i]);
    }
#endif

    uint32_t ox = cons->cursor_x, oy = cons->cursor_y, os = cons->puts_sent;
    console_write(cons, msg->data, len);

    /* Paint the tail run: the shell blocks on its next read right after a
     * burst, so an unflushed tail would leave the prompt invisible until
     * more output arrives. Cursor position rides each PUTS (GUI draws the
     * underline at the run end), so no CURSOR RPC is needed here — unless
     * the chunk moved the cursor without painting anything (bare newlines,
     * tabs), in which case the underline would lag one chunk behind. */
    console_flush_run(cons);
    if (cons->puts_sent == os && (cons->cursor_x != ox || cons->cursor_y != oy) && msg->tty_id == active_console)
        console_update_cursor(cons);
}

/*
 * Handle kernel boot log message
 */
static void handle_kernel_boot_log(const msg_kernel_boot_log_t *msg)
{
    console_state_t *cons = &consoles[0]; /* Boot log goes to console 0 */
    uint32_t len = ipc_payload_len(msg->len, sizeof(msg->data));

    /* Append to boot log buffer */
    for (uint32_t i = 0; i < len && cons->boot_log_len < 4096; i++)
    {
        cons->boot_log[cons->boot_log_len++] = msg->data[i];
    }

    /* Display immediately */
    console_write(cons, msg->data, len);
    console_flush_run(cons);

    /* Update display if console 0 is active */
    if (active_console == 0)
    {
        console_update_cursor(cons);
    }
}

#endif /* CONSOLE_RPC_H */
