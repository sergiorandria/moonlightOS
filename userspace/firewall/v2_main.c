/* userspace/firewall/v2_main.c - S3 firewall ELF (U-mode, phase 1).
 * STAGED: not in `all` or the initrd (see userspace/STAGING.md).
 *
 * Freestanding rv64, V2 UABI only (ecalls 0..7, see kernel/kboot.c). Linked
 * at the frame-window base via userspace/v2_user.ld; entry is _v2_start
 * (firewall/firewall_start.S) which sets gp and calls firewall_main.
 *
 * Role: policy gate between the AppVM client (qube 0) and the net stub
 * (qube 5). Live packets arrive ONLY as broker-approved pushes:
 *   T_DELIVER [5, rpc, slot, len] from sender_qube == 2 (qrexec)
 * with rpc == RPC_NET_SEND. The kernel stamps the sender qube, so the
 * approval provenance is unforgable; a direct T_CALL(net.send) is answered
 * INVALID, forcing clients through the qrexec ASK path.
 *
 * Authorization at this layer is approval + R-only grant + len bound: the
 * T_DELIVER carries no expected frame hash (S2 pinning covers control words
 * only), so NO frame-hash comparison happens here. Byte integrity is
 * verified net-side against the firewall-computed h in T_FWD[slot,len,h].
 * The decide runs against the approved client label 0 (T_DELIVER carries no
 * src; the broker ASK row pinned src == 0 before approval).
 *
 * Addressed-EP protocol handled here (received on EP5; all messages <= 4 words):
 *   T_DELIVER [5, 3, slot, len]  qrexec -> firewall (approved net.send)
 *   T_CALL    [1, 5, slot, len]  adminvm -> firewall (filter reload, qube 3)
 *   T_DONE    [7, slot, 0, 0]    net -> firewall (forward complete)
 *   reply     [0] = OK, [-1] = INVALID
 * Forward path: MAP slot at scratch vpn 8 -> fw_decide over the bytes ->
 *   ALLOW: GRANT the cap to the net thread's IN slot + SEND
 *     T_FWD [6, NET_IN_SLOT, len, h] -> "FW: allow"
 *   ASK:   UNMAP, reply INVALID, "FW: deny" (no prompter path from
 *     the firewall; ASK rows document intent, resolve as deny)
 *   DENY:  UNMAP, reply INVALID, "FW: deny"
 * Single-flight is emergent: one RECV is processed per loop iteration;
 * no state is held across iterations (the scratch vpn is always UNMAPped
 * before continuing), so a second arrival simply processes next.
 *
 * Ruleset v0 (boot): {0, UDP, 53, ALLOW}, {0, TCP, 443, ASK},
 * {ANY, ANY, ANY, DENY}. Reload swaps the table only on
 * fw_reload_validate >= 0, else "FW: reload kept". All policy state is
 * stack-local (no globals cross qubes); string literals are private
 * rodata (U-mapped).
 */
#include <stdint.h>

#include "fw.h"
#include "../../kernel/qube.h" /* qube_fnv1a: the packet hash net verifies */
#include "services/topology.h" /* RPC ids + qube/tid names, catalog-derived */
#include "services/v2_uabi.h"  /* syscall numbers, INVOKE sub-ops, ecall stubs */


#include "v2_main_protocol.h"

/* u_ecall3/u_ecall4/u_putc/u_puts/u_send/u_recv/u_invoke/u_reply come from
 * services/v2_uabi.h; this compartment keeps no syscall port of its own. */

void firewall_main(void)
{
#include "v2_main_boot.h"

    u_puts("FW: up\n");

    for (;;) { /* bound: inf - service loop */
#include "v2_main_loop.h"

#include "v2_main_done.h"

#include "v2_main_reload.h"

#include "v2_main_forward.h"
    }
}
