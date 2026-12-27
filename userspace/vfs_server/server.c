/* vfs_server - microkernel VFS with kernel-equivalent validation.
 * STAGED: not in `all` or the initrd (see userspace/STAGING.md).
 *
 * Threat model: mutually untrusted clients share this server through one
 * endpoint. The kernel authenticates the sender (msg.sender_tcb, clamped to
 * 0xFFFFFFFF when unknown); ALL per-client state is keyed on it, every
 * operation re-validates rights and bounds, and all arithmetic is wrap-safe.
 *
 * Trust boundary (M-mode today): the server image shares the address space
 * with clients, so containment here is capability discipline + validation +
 * proofs + tests. U-mode adds hardware isolation without changing this API:
 * file data already moves only via transferred Frame caps, never by ambient
 * pointer authority (in M-mode the cap integer names the frame; under
 * purecap the tag/length check enforces it).
 *
 * Error convention: 0 ok, >0 fd/byte-count, -1 denied/failed (kerror_t
 * mapped at the IPC edge where it matters).
 */
#include "../abi/types.h"
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#include "server_state.h"
#include "server_helpers.h"
#include "server_create.h"
#include "server_namespace.h"
#include "server_io.h"
#include "server_rpc.h"
