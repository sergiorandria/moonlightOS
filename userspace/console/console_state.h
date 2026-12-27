/*
 * console_state.h - virtual console array and RPC forward declarations.
 *
 * Verbatim split from console.c; included only by that translation
 * unit. Not standalone: shares console state, paint-run helpers and
 * RPC declarations defined in earlier unity headers.
 */
#ifndef CONSOLE_STATE_H
#define CONSOLE_STATE_H

/* Console state (12 virtual consoles) */
static console_state_t consoles[CONSOLE_COUNT];
static uint32_t active_console = 0; /* Currently visible console (0-11) */

/* Forward declarations */
static void handle_gui_key_event(const msg_key_event_t *msg);
static void handle_gui_mouse_event(const msg_mouse_event_t *msg);
static void handle_tty_write(const msg_tty_write_t *msg);
static void handle_kernel_boot_log(const msg_kernel_boot_log_t *msg);

#endif /* CONSOLE_STATE_H */
