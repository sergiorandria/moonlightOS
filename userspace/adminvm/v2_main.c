/* userspace/adminvm/v2_main.c - S2 AdminVM console approver (U-mode ELF).
 *
 * Freestanding rv64, V2 UABI only (ecalls 0..7, see kernel/kboot.c). Linked
 * at the frame-window base via userspace/v2_user.ld; entry is _v2_start
 * (adminvm/adminvm_start.S) which sets gp and calls adminvm_main.
 *
 * Role: the human confirm path for Ask-gated calls. Registers with the
 * qrexec broker via T_HELLO (the broker learns our kernel-stamped tid and
 * NOTIFYs it per ask), then runs a WAIT loop: on wake, RECV the queued
 * T_ASK record, print the pinned hash, show the y/n prompt via PUTC, and
 * SEND the T_DECIDE verdict back. There is no GETC in the V2 UABI, so the
 * operator answers from the shell (`approve`/`deny <idx> <hash>` applets,
 * hash-pinned verdicts on EP4) and this service auto-denies on timeout.
 * It must never auto-approve. See userspace/STAGING.md. The decision bytes still
 * travel the full SEND/RECV + hash re-check path in the broker.
 *
 * Non-ASK messages taken by accident are re-SENT (cooperative
 * addressed-EP sharing with the broker). All state is stack-local; string
 * literals are private rodata (U-mapped).
 */
#include <stdint.h>

#include "v2_main_protocol.h"

#include "v2_main_ecall.h"

#include "v2_main_ipc.h"


void adminvm_main(void)
{
#include "v2_main_register.h"

#include "v2_main_loop.h"
}
