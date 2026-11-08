/* topology.h - the service topology, as one derived view of kernel/services.h.
 *
 * The broker's routing used to be three independent restatements of the same
 * facts, all as bare integers:
 *   - kernel/kboot.c wrote qube_of[] with literals (qube 6 for vaulT, 7 for
 *     cryptblk);
 *   - qrexec_server carried svc_of_qube[] = {0,2,3,4,5,6,8,9} (qube -> tid)
 *     and rpc_svc[] = {0,6,6,5,0,4,0,6,6,7} (rpc -> qube);
 *   - firewall repeated two RPC ids plus the four labels it talks to.
 * Integers there are unreviewable: renumber a tid in kernel/services.h and the
 * three tables go stale, and a stale table does not fail to build -- it
 * delivers the call to the wrong compartment, or to no one at all. This header
 * writes the tables in catalog names instead, so renumbering the catalog moves
 * them along, and it pins their extents with sizeof so adding a qube or an rpc
 * id cannot silently run off the end.
 *
 * What stays unchecked here, on purpose: whether a service is *actually*
 * spawned in the qube its row claims. That is boot wiring, not arithmetic, and
 * tests/test_topology.c checks it against kernel/services.h's
 * V2_BOOT_ISOLATED list (the same list kboot expands into qube_of[]).
 */
#ifndef V2_SERVICE_TOPOLOGY_H
#define V2_SERVICE_TOPOLOGY_H

#include <stddef.h>

#include "../../../kernel/services.h"

/* ---- RPC ids: one home for the broker and every service it addresses -----
 * The broker routes on the id and the target service switches on the same
 * id, so a copy that drifts does not fail to build -- it misroutes. Firewall
 * used to keep its own copies of the two it answers. */
#define RPC_KEYS_SIGN 1
#define RPC_CLIPBOARD 2
#define RPC_NET_SEND 3
#define RPC_NET_FWD 4
#define RPC_FILTER_RELOAD 5
#define RPC_NET_DONE 6
#define RPC_VAULT_UNWRAP 7
#define RPC_VAULT_REWRAP 8
#define RPC_VOL_FORMAT 9
#define ML_RPC_MAX 9

/* ---- qube label -> the tid (= its EP) that owns it ----------------------
 * Every live service qube has exactly one owner. An unwritten row reads as 0,
 * which means "no service here": the demo qube (QUBE_DEMO), the QUBE_GUI
 * label (gui runs in qube 0), and every label above the catalog. No service
 * is addressed at tid 0 (thread 0 is the kernel; the T_* catalog starts at
 * T_MEM = 2), so 0 is unambiguous as the "no service" result. */
static const unsigned long ml_svc_of_qube[V2_QUBES_MAX] = {
    [QUBE_MEM] = T_MEM,
    [QUBE_QREXEC] = T_QREXEC,
    [QUBE_ADMIN] = T_ADMIN,
    [QUBE_FW] = T_FIREWALL,
    [QUBE_NET] = T_NET,
    [QUBE_VAULT] = T_VAULT,
    [QUBE_CRYPT] = T_CRYPTBLK,
};

/* ---- rpc id -> the qube that must receive it ---------------------------
 * 0 = no boot route: the broker answers INVALID and denies, so an id without
 * a row can never be delivered anywhere (fail closed). NET_FWD and NET_DONE
 * have no row on purpose -- they are broker/firewall-to-net traffic that no
 * client may initiate. */
static const unsigned long ml_rpc_qube[ML_RPC_MAX + 1] = {
    [RPC_KEYS_SIGN] = QUBE_VAULT,
    [RPC_CLIPBOARD] = QUBE_VAULT,
    [RPC_NET_SEND] = QUBE_NET,
    [RPC_FILTER_RELOAD] = QUBE_FW,
    [RPC_VAULT_UNWRAP] = QUBE_VAULT,
    [RPC_VAULT_REWRAP] = QUBE_VAULT,
    [RPC_VOL_FORMAT] = QUBE_CRYPT,
};

/* Extents are structural, not a call-site convention: sizeof is the only way
 * to static-assert a table's shape, and it fails the build the moment a
 * catalog label is added that the table does not cover. */
_Static_assert(sizeof(ml_svc_of_qube) / sizeof(ml_svc_of_qube[0]) ==
                   (size_t)V2_QUBES_MAX,
               "topology: service table must cover every qube label");
_Static_assert(sizeof(ml_rpc_qube) / sizeof(ml_rpc_qube[0]) ==
                   (size_t)ML_RPC_MAX + 1,
               "topology: rpc table must cover every rpc id");

/* Bounds live in the lookups, so no caller can index past either table: an
 * out-of-catalog label resolves to 0 (no service) instead of reading memory
 * past the array. Both inline to a compare and a load. */
static inline unsigned long ml_svc_tid(unsigned long qube)
{
    return qube < (unsigned long)V2_QUBES_MAX ? ml_svc_of_qube[qube] : 0UL;
}

static inline unsigned long ml_rpc_qube_of(unsigned long rpc)
{
    return rpc <= (unsigned long)ML_RPC_MAX ? ml_rpc_qube[rpc] : 0UL;
}

#endif /* V2_SERVICE_TOPOLOGY_H */
