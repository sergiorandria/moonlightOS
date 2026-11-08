/* tests/test_topology.c - broker routing vs the kernel's service catalog.
 *
 * The qrexec broker decides two things per call: which qube receives the rpc,
 * and which tid owns that qube. Both were hand-written integer tables inside
 * the broker (qube -> tid, rpc -> qube) with nothing tying them to
 * kernel/services.h or to kboot's qube_of[]. Renumbering a tid, or moving a
 * service to another qube, left them stale -- and a stale table does not fail
 * to build, it delivers the call to the wrong compartment.
 *
 * The tables now live in userspace/include/services/topology.h, written in
 * catalog names, and kernel/services.h owns the boot placement as one list
 * (V2_BOOT_ISOLATED) that kboot expands into qube_of[]. What no compiler can
 * see is that placement and routing agree, so this test asserts it: an
 * isolated service must be the owner of the qube it is placed in, and every
 * routed rpc must resolve to the compartment that answers it.
 *
 * It also covers the label allocator QCREATE uses (services.h
 * v2_qube_label_next): a fresh qube must never receive a label the boot
 * placement already owns, because qube equality is what grants mutual trust
 * (qube_raw_ok) -- a recycled label would join the new qube to that service's
 * trust domain.
 *
 * Pure host test: headers only, no target, no syscalls.
 */
#include <stdio.h>

#include "../kernel/services.h"
#include "../userspace/include/services/topology.h"

static int failures;

static void check(int cond, const char *what)
{
    if (cond) {
        printf("PASS %s\n", what);
    } else {
        printf("FAIL %s\n", what);
        failures++;
    }
}

/* A row must name a real compartment. tid 0 is thread 0 (kernel), never a
 * service, and the "no service" sentinel must not collide with it. */
static void check_rows_name_live_compartments(void)
{
    unsigned long q;
    int bad = 0;

    for (q = 0; q < (unsigned long)V2_QUBES_MAX; q++) { /* bound: V2_QUBES_MAX */
        unsigned long t = ml_svc_of_qube[q];
        if (t == 0)
            continue;
        if (t >= (unsigned long)V2_CAP_THREADS)
            bad++;
        if (t == (unsigned long)T_DEMO_A)
            bad++;
    }
    check(bad == 0, "every service row names a live compartment");
}

/* Two qubes may not claim the same owner: delivery would then have to pick
 * one, and the policy match (on qube) would disagree with it. */
static void check_owners_are_unique(void)
{
    unsigned long q1, q2;
    int dup = 0;

    for (q1 = 0; q1 < (unsigned long)V2_QUBES_MAX; q1++) { /* bound: V2_QUBES_MAX */
        if (ml_svc_of_qube[q1] == 0)
            continue;
        for (q2 = q1 + 1; q2 < (unsigned long)V2_QUBES_MAX; q2++) /* bound: V2_QUBES_MAX */
            if (ml_svc_of_qube[q1] == ml_svc_of_qube[q2])
                dup++;
    }
    check(dup == 0, "no compartment owns two qubes");
}

/* QCREATE's label allocator, walked end to end. Three properties: it never
 * returns a claimed label, it never returns the same label twice, and it
 * enumerates exactly the free set below the catalog end. */
static void check_label_allocator(void)
{
    unsigned char l = 1;
    unsigned char prev = 0;
    int n = 0, bad = 0, expected = 0;

    while (l != 0) { /* bound: V2_QUBES_MAX - 1 labels */
        unsigned char got = v2_qube_label_next(l);
        if (got == 0)
            break;
        if (v2_qube_label_claimed((unsigned long)got))
            bad++;
        if (prev != 0 && got <= prev)
            bad++;
        prev = got;
        n++;
        l = (unsigned char)(got + 1);
    }
    check(bad == 0, "allocator returns no boot-claimed or repeated label");

    for (l = 1; l < (unsigned char)V2_QUBES_MAX; l++) /* bound: V2_QUBES_MAX */
        if (!v2_qube_label_claimed((unsigned long)l))
            expected++;
    check(n == expected, "allocator covers every free label exactly once");

    check(v2_qube_label_next(0) == 1, "allocation starts at label 1");
    check(v2_qube_label_next((unsigned char)V2_QUBES_MAX) == 0,
          "allocator stops at the catalog end");
    check(!v2_qube_label_claimed(0), "label 0 is never claimed");
    check(v2_qube_label_claimed((unsigned long)QUBE_VAULT),
          "vault's label is claimed");
    check(v2_qube_label_claimed((unsigned long)QUBE_CRYPT),
          "cryptblk's label is claimed");
}

/* The boot-placed labels must never appear in the allocation order. Checked
 * against the placement list directly rather than through
 * v2_qube_label_claimed(), so a broken predicate cannot make a broken
 * allocator look correct. */
static void check_boot_labels_never_allocated(void)
{
    static const unsigned char boot_labels[] = {
#define TOPO_BOOT_ROW(tid, q) (unsigned char)(q),
        V2_BOOT_ISOLATED(TOPO_BOOT_ROW)
#undef TOPO_BOOT_ROW
    };
    unsigned long i;
    int hit = 0;

    for (i = 0; i < sizeof boot_labels / sizeof boot_labels[0]; i++) { /* bound: rows */
        unsigned char l = 1;
        while (l != 0) { /* bound: V2_QUBES_MAX - 1 labels */
            unsigned char got = v2_qube_label_next(l);
            if (got == 0)
                break;
            if (got == boot_labels[i])
                hit = 1;
            l = (unsigned char)(got + 1);
        }
    }
    check(!hit, "allocator never offers a boot-placed label");
}

/* The one fact spanning both files: kboot places tid T in qube Q, so the
 * broker must route Q to T. Expanded from the same list kboot uses, which is
 * why a placement change cannot silently leave the broker behind. */
/* Rows expand to complete statements (terminator included), because the
 * list joins its X calls with whitespace only. */
#define TOPO_CHECK_PLACED(tid, q)                                        \
    do {                                                                 \
        check(ml_svc_of_qube[q] == (unsigned long)(tid),                 \
              "boot placement " #tid " owns " #q);                       \
        check(ml_svc_tid(q) == (unsigned long)(tid),                     \
              "lookup resolves " #q " to " #tid);                        \
    } while (0);

/* rpc -> qube -> tid, the exact two-step the broker performs per call. */
#define TOPO_CHECK_ROUTE(rpc_id, q_expected, t_expected)                    \
    do {                                                                    \
        unsigned long q_ = ml_rpc_qube_of(rpc_id);                          \
        check(q_ == (unsigned long)(q_expected),                            \
              #rpc_id " routes to " #q_expected);                           \
        check(ml_svc_tid(q_) == (unsigned long)(t_expected),                \
              #rpc_id " is delivered to " #t_expected);                     \
    } while (0);

int main(void)
{
    check_rows_name_live_compartments();
    check_owners_are_unique();
    check_label_allocator();
    check_boot_labels_never_allocated();

    V2_BOOT_ISOLATED(TOPO_CHECK_PLACED)

    /* Every rpc the boot policy has a row for, end to end. */
    TOPO_CHECK_ROUTE(RPC_KEYS_SIGN, QUBE_VAULT, T_VAULT);
    TOPO_CHECK_ROUTE(RPC_CLIPBOARD, QUBE_VAULT, T_VAULT);
    TOPO_CHECK_ROUTE(RPC_NET_SEND, QUBE_NET, T_NET);
    TOPO_CHECK_ROUTE(RPC_FILTER_RELOAD, QUBE_FW, T_FIREWALL);
    TOPO_CHECK_ROUTE(RPC_VAULT_UNWRAP, QUBE_VAULT, T_VAULT);
    TOPO_CHECK_ROUTE(RPC_VAULT_REWRAP, QUBE_VAULT, T_VAULT);
    TOPO_CHECK_ROUTE(RPC_VOL_FORMAT, QUBE_CRYPT, T_CRYPTBLK);

    /* Fail-closed rows: an unrouted rpc and a service-less qube both resolve
     * to 0, which the broker treats as INVALID and deny-audits. net.fwd and
     * net.done are broker/net traffic that no client may initiate. */
    check(ml_rpc_qube_of(RPC_NET_FWD) == 0, "net.fwd has no boot route");
    check(ml_rpc_qube_of(RPC_NET_DONE) == 0, "net.done has no boot route");
    check(ml_rpc_qube_of(0) == 0, "rpc 0 has no route");
    check(ml_rpc_qube_of((unsigned long)ML_RPC_MAX + 1) == 0,
          "rpc past the table has no route");
    check(ml_svc_tid((unsigned long)QUBE_DEMO) == 0, "demo qube has no service");
    check(ml_svc_tid((unsigned long)QUBE_GUI) == 0, "gui label has no service");
    check(ml_svc_tid((unsigned long)V2_QUBES_MAX) == 0,
          "out-of-catalog qube resolves to 0");
    check(ml_svc_tid(0xFFFFUL) == 0, "wild qube label resolves to 0");

    if (failures)
        printf("FAIL topology (%d)\n", failures);
    else
        printf("PASS topology\n");
    return failures ? 1 : 0;
}
