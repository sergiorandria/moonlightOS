/*
 * tty.c - TTY Service Implementation
 *
 * Terminal line discipline and session management.
 *
 * Key design: blocking reads.
 *   When an application sends MSG_APP_READ and no line is ready yet,
 *   the TTY stashes the caller in pending_readers[] WITHOUT replying.
 *   When Enter is pressed (tty_process_enter), we flush all pending
 *   readers by sending them the completed line. This gives true blocking
 *   semantics without a busy-wait poll loop in the shell.
 */

#include "tty.h"
#include "services/ipc_helpers.h"
#include "services/ipc_protocol.h"
#include <stdint.h>

#include "tty_state.h"
#include "tty_debug.h"
#include "tty_lifecycle.h"
#include "tty_rpc.h"
#include "tty_input.h"
#include "tty_flush.h"
#include "tty_read.h"
#include "tty_write.h"
