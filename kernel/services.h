/* kernel/services.h - Boot thread / endpoint / qube catalog.
 *
 * Mechanism names only. Policy, drivers, and protocol live in userspace.
 * Boot services occupy tids 1..10 plus console/tty at 20/21 (moved there
 * when qrexec/adminvm/firewall joined the catalog at 3/4/5). Threads
 * 11..19 are the app compartment range (kinternal.h T_APP_FIRST/T_APP_LAST):
 * applications are separate ELFs spawned on demand, so they are not catalog
 * entries and are deliberately absent here. Tids 22/23 are the spare pair
 * for the next boot service; anything beyond that waits on a
 * V2_CAP_THREADS bump + proof replay and spawns as U-mode ELFs.
 */
#ifndef V2_SERVICES_H
#define V2_SERVICES_H

#include "caps.h"
#include "ipc.h"
#include "qube.h"

#define T_TID0 0
#define T_TID1 1
#define T_MEM 2
#define T_QREXEC 3
#define T_ADMIN 4
#define T_FIREWALL 5
#define T_NET 6
#define T_CAP_SCRATCH 7
#define T_VAULT 8
#define T_CRYPTBLK 9
#define T_GUI 10
#define T_CONSOLE 20
#define T_TTY 21

#define EP_OF_TID(t) (t) /* EP i owned by tid i */

#define QUBE_DEMO 0
#define QUBE_MEM 1
#define QUBE_QREXEC 2
#define QUBE_ADMIN 3
#define QUBE_FW 4
#define QUBE_NET 5
#define QUBE_VAULT 6
#define QUBE_CRYPT 7
#define QUBE_GUI 8

/* Future userspace qubes (not allocated). Named so stubs compile against
 * one catalog; values are invalid labels until V2_QUBES_MAX grows. */
#define QUBE_USB_RESERVED 9
#define QUBE_AUDIO_RESERVED 10
#define QUBE_FS9P_RESERVED 11

/* Boot qube placement: the quarantined services, and the only isolation
 * seeds at boot. qube_init leaves every other tid in qube 0, so a row here
 * means "this service must run in qube Q" and its absence means "no
 * quarantine required". One list, two readers:
 *   - kernel/kboot.c expands it into qube_of[] (no literal qube numbers);
 *   - tests/test_topology.c expands it to cross-check the qrexec broker's
 *     deliver table, so a service moved to another qube without updating the
 *     broker fails the gate instead of delivering calls to the wrong qube.
 * Adding a row is therefore a two-file change at most, and forgetting the
 * second file is a test failure rather than a routing bug.
 *
 * The list joins its X calls with whitespace only, so X must expand to a
 * complete statement, terminator included (see kboot.c's V2_PLACE_QUBE). */
#define V2_BOOT_ISOLATED(X) \
    X(T_QREXEC, QUBE_QREXEC) \
    X(T_ADMIN, QUBE_ADMIN)   \
    X(T_FIREWALL, QUBE_FW)   \
    X(T_VAULT, QUBE_VAULT)  \
    X(T_CRYPTBLK, QUBE_CRYPT)

/* Does a boot-placed service already own this label? QCREATE must never hand a
 * fresh qube a label that denotes a boot service: qube equality is what grants
 * mutual trust (qube_raw_ok), so a recycled label would silently join the new
 * qube to the vault's trust domain. */
static inline int v2_qube_label_claimed(unsigned long label)
{
    int claimed = 0;
#define V2_LABEL_MATCH(tid, q)       \
    if (label == (unsigned long)(q)) \
        claimed = 1;
    V2_BOOT_ISOLATED(V2_LABEL_MATCH)
#undef V2_LABEL_MATCH
    return claimed;
}

/* Lowest allocatable label at or above `from`: skips the labels the boot
 * placement claims and stops at the catalog end. Returns 0 when nothing is
 * free -- 0 is never allocatable (it is the client qube (QUBE_DEMO) and the default for
 * every tid the placement does not move). */
static inline unsigned char v2_qube_label_next(unsigned char from)
{
    unsigned long l = from ? (unsigned long)from : 1UL;
    while (l < (unsigned long)V2_QUBES_MAX) /* bound: V2_QUBES_MAX */
    {
        if (!v2_qube_label_claimed(l))
            return (unsigned char)l;
        l++;
    }
    return 0;
}

_Static_assert(T_GUI + 1 <= V2_CAP_THREADS, "boot catalog must fit the cap model");
_Static_assert(T_TTY < V2_CAP_THREADS, "console/tty must fit the cap model");
_Static_assert(T_GUI + 1 <= V2_NEP, "boot catalog must fit the endpoint table");
_Static_assert(QUBE_GUI + 1 == V2_QUBES_MAX, "live catalog must match qube labels");

#endif /* V2_SERVICES_H */
