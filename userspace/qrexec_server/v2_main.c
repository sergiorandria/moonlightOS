/* userspace/qrexec_server/v2_main.c - S2 qrexec policy broker (U-mode ELF).
 * STAGED: not in `all` or the initrd (see userspace/STAGING.md).
 *
 * Freestanding rv64, V2 UABI only (ecalls 0..7, see kernel/kboot.c). Linked
 * at the frame-window base via userspace/v2_user.ld; entry is _v2_start
 * (qrexec_server/qrexec_start.S) which sets gp and calls qrexec_main.
 *
 * Role: every cross-qube call arrives on EP3 as T_CALL. The kernel stamps
 * the sender tid (a1) and sender qube label (a2) into RECV results, so the
 * client label is unforgable: policy matches on the stamped qube, never on
 * client-supplied bytes (anti-spoof). The payload hash is pinned at call
 * time with qube_fnv1a over the received words; the AdminVM decision must
 * present the same hash or the decide is dropped (re-checked, never
 * trusted).
 *
 * Addressed-EP protocol (received on EP3; all messages <= V2_MSG_MAX = 4 words):
 *   T_CALL    [1, rpc, arg0, arg1]      client -> qrexec
 *   T_DECIDE  [2, idx, approve, hash]   adminvm -> qrexec (hash = pinned)
 *   T_ASK     [3, idx, rpc, hash]       qrexec -> adminvm (queued ask)
 *   T_HELLO   [4, 0, 0, 0]              adminvm -> qrexec (register tid)
 *   T_DELIVER [5, rpc, arg0, arg1]      qrexec -> dst service (approved)
 *   reply     [0] = OK, [1] = PENDING, [-1] = INVALID/DENY
 *
 * Backpressure is explicit rendezvous: SEND queues + blocks the sender
 * until a RECV takes the message (kernel IPC). The broker therefore never
 * drops; a missing AdminVM stalls Ask delivery, it does not bypass it
 * (fail closed). String literals are private rodata (U-mapped); all policy
 * state is stack-local (no globals cross qubes).
 */
#include <stdint.h>

#include "../../kernel/qube.h" /* the policy predicates this broker evaluates */
#include "services/topology.h" /* RPC ids + qube/tid routes, catalog-derived */
#include "services/v2_uabi.h"  /* syscall numbers + ecall stubs, shared */

#include "v2_main_protocol.h"

#include "v2_main_format.h"

void qrexec_main(void)
{
#include "v2_main_boot.h"

    u_puts("QREXEC: up\n");
    u_puts("AUD: boot nrules=7\n");

    for (;;) { /* bound: inf - service loop */
#include "v2_main_loop.h"

#include "v2_main_hello.h"

#include "v2_main_decide.h"

#include "v2_main_call.h"
    }
}
