/*
 * tty_state.h - TTY state array and RPC forward declarations.
 *
 * Verbatim split from tty.c; included only by that translation unit.
 * Not standalone: shares TTY state, debug helpers and log policy
 * defined in earlier unity headers.
 */
#ifndef TTY_STATE_H
#define TTY_STATE_H

/* TTY state array */
static tty_state_t ttys[TTY_COUNT];

/* Forward declarations */
static void handle_console_input(const msg_console_input_t *msg);
static void handle_app_open(const msg_app_open_t *msg, uint32_t sender);
static void handle_app_read(const msg_app_read_t *msg, uint32_t sender);
static void handle_app_write(const msg_app_write_t *msg, uint32_t sender);
static void handle_app_ioctl(const msg_tty_ioctl_t *msg, uint32_t sender);

#endif /* TTY_STATE_H */
