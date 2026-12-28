/*
 * ipc_helpers.c - IPC helper function implementations
 *
 * Uses the V2 IPC ABI with moonlight_msg_t structures.
 * ALL messages are sent inline (≤ 4 words = 32 bytes).
 * The shared memory path at 0x80700000 is removed — the kernel never
 * mapped that region, so any access would page-fault.
 *
 * Callers must ensure all IPC structs fit in 32 bytes by using
 * TTY_BUF_SIZE = 16 and chunking larger transfers across multiple sends.
 */

#include "services/ipc_helpers.h"
#include "moonlight.h"
#include "services/ipc_protocol.h"
#include <stdint.h>

#include "ipc_helpers_state.h"

#include "ipc_helpers_stash.h"

#include "ipc_helpers_copy.h"

#include "ipc_helpers_send_sync.h"

#include "ipc_helpers_send_async.h"

#include "ipc_helpers_recv.h"

#include "ipc_helpers_reply.h"
