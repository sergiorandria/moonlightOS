/* kernel/dev_leaves.h - Which MMIO windows exist, and who may hold them.
 *
 * Per-device MMIO (R1.2): a live virtio owner's leaf maps EXACTLY ONE page -
 * the transport the kernel discovered for that device at boot - at slot 0 of
 * the owner's window; every other slot stays invalid. The page for discovered
 * index i is VIRTIO0_BASE + i*0x1000 (dev_leaf_page_pa below). Two owners
 * MUST have distinct discovered indices; equal indices would map the same
 * device registers into both, which is the defect R1.2 closes
 * (dev_leaf_indices_distinct). An absent device (no transport found) maps a
 * kernel-owned read-only zero page instead, so its window is still readable
 * and the driver parks without faulting. Live leaves are folded into the
 * owner's tables by vm_wire_device_leaves() (called from kboot after
 * device_init discovers the transports, before the first thread runs).
 * Reserved rows name future devices so stubs compile against one catalog;
 * kboot MUST NOT map a leaf whose owner is DEV_LEAF_UNOWNED (no tid until a
 * proof bump of V2_CAP_THREADS).
 *
 * Host-testable: no MMIO, no page tables. dev_leaf_page_pa(), dev_leaf_fill()
 * and dev_leaf_indices_distinct() are the SAME pure helpers the kernel TU
 * (dev_wire.c) consumes to build the leaves, so the host test drives the real
 * mapping + fill policy (including the aliasing mutant), never a parallel copy.
 *
 * Teardown (R1.3): dev_leaf_owned_windows() is the one home for "which l1
 * rows does tid own". vm_clear_device_leaves() (kernel/vm.c) consumes it to
 * zero exactly those rows on QDESTROY, so a reused slot inherits no device
 * window and no index list is hardcoded in a second place.
 */
#ifndef V2_DEV_LEAVES_H
#define V2_DEV_LEAVES_H

#include "dev.h"
#include "services.h"

#define DEV_LEAF_UNOWNED 0xFFu
#define DEV_LEAVES_MAX 18

/* Live virtio windows: net, blk, rng, kbd, mouse (bound for the distinctness
 * scan). One transport page per window, stride 0x1000. */
#define DEV_LEAF_WINDOWS_MAX 5
#define DEV_LEAF_STRIDE 0x1000UL
#define DEV_LEAF_ABSENT 0xFFFFFFFFu /* no transport discovered (mirrors VIRTIO_IRQ_NOT_FOUND) */

typedef struct
{
    uint8_t owner;      /* tid, or DEV_LEAF_UNOWNED */
    uint8_t vpn1;       /* l1 index in that thread's tables; 0 if unmapped */
    uint16_t pages;     /* 4K pages in the leaf; 0 if unmapped; 1 for a live virtio owner */
    uint32_t virtio_id; /* 0 = not a virtio transport (PCI/LFB/etc.) */
} dev_leaf_desc_t;

/* Virtio-mmio window base: DTB-authoritative on target (timebase.c
 * v2_virtio_base_v, set before device discovery), QEMU-virt constant
 * on host builds. */
static inline unsigned long dev_virtio_base(void)
{
#if defined(__riscv)
    extern unsigned long v2_virtio_base_v;
    return v2_virtio_base_v;
#else
    return VIRTIO0_BASE;
#endif
}

/* The one transport page a live owner maps for discovered index idx:
 * virtio_base + idx*0x1000. Returns 0 when idx names no transport
 * (DEV_LEAF_ABSENT or out of range) - the kernel maps its read-only zero
 * page there, never a device page it does not own. */
static inline unsigned long dev_leaf_page_pa(unsigned idx)
{
    if (idx >= (unsigned)VIRTIO_NTRANSPORTS)
        return 0;
    return dev_virtio_base() + (unsigned long)idx * DEV_LEAF_STRIDE;
}

/* The one slot policy for every owner leaf: slot 0 carries the single page
 * the owner may reach, every other slot stays 0 (invalid). A zero PA writes
 * no entry, so the caller maps its own read-only zero page. leaf is one Sv39
 * l0 table (512 entries); dev_wire.c wraps the returned PA in a PTE and the
 * host test asserts this policy directly. */
static inline unsigned long dev_leaf_fill_pa(uint64_t *leaf, unsigned long pa)
{
    int k;
    for (k = 0; k < 512; k++) /* bound: one Sv39 l0 table */
        leaf[k] = 0;
    if (pa != 0)
    {
        leaf[0] = (uint64_t)pa;
        return pa;
    }
    return 0;
}

/* Fill one owner leaf with the page the owner may reach: the discovered
 * transport page dev_leaf_page_pa(idx) at slot 0. An index that names no
 * transport (DEV_LEAF_ABSENT or out of range) writes NO valid entry - the
 * kernel then maps its read-only zero page at slot 0 itself, so a device page
 * the owner does not own is never mapped. Returns the slot-0 device PA
 * (0 = none). Non-virtio windows (UART0) call dev_leaf_fill_pa directly. */
static inline unsigned long dev_leaf_fill(uint64_t *leaf, unsigned idx)
{
    unsigned long pa = dev_leaf_page_pa(idx); /* 0 for absent/out-of-range */
    return pa == 0 ? dev_leaf_fill_pa(leaf, 0) : dev_leaf_fill_pa(leaf, pa);
}

/* True iff every index names a real transport and all are pairwise distinct.
 * Absent owners (DEV_LEAF_ABSENT) hold no page and are skipped. This is the
 * whole-window R1.2 invariant: equal indices would alias two owners onto one
 * device page. Fails closed on a bad pointer/count. */
static inline int dev_leaf_indices_distinct(const unsigned *idx, int n)
{
    int a, b;
    if (!idx || n < 0 || n > DEV_LEAF_WINDOWS_MAX)
        return 0;
    for (a = 0; a < n; a++)
    { /* bound: DEV_LEAF_WINDOWS_MAX */
        if (idx[a] == DEV_LEAF_ABSENT)
            continue;
        if (idx[a] >= (unsigned)VIRTIO_NTRANSPORTS)
            return 0;
        for (b = a + 1; b < n; b++)
        { /* bound: DEV_LEAF_WINDOWS_MAX */
            if (idx[b] == DEV_LEAF_ABSENT)
                continue;
            if (idx[b] == idx[a])
                return 0;
        }
    }
    return 1;
}

/* Bound: DEV_LEAVES_MAX. Live rows must match vm_wire_device_leaves()
 * wiring: each live virtio row is exactly one page (the discovered
 * transport). */
static const dev_leaf_desc_t v2_dev_leaves[DEV_LEAVES_MAX] = {
    {T_NET, 5, 1, VIRTIO_DEV_NET},
    {T_CRYPTBLK, 6, 1, VIRTIO_DEV_BLK},
    {T_VAULT, 5, 1, VIRTIO_DEV_RNG},
    {T_GUI, 6, 469, 0},               /* LFB (PCI BAR0): 800x600x32 = 469 pages */
    {T_GUI, 7, 2, 0},                 /* display config page + VBE regs page */
    {T_GUI, 3, 1, 0},                 /* UART0 serial input (not virtio) */
    {T_GUI, 9, 1, VIRTIO_DEV_INPUT},  /* keyboard transport */
    {T_GUI, 10, 1, VIRTIO_DEV_INPUT}, /* mouse transport */
    {T_GUI, 15, 1, 0},               /* Goldfish RTC: wall clock, R only */
    {DEV_LEAF_UNOWNED, 0, 0, VIRTIO_DEV_GPU},
    {DEV_LEAF_UNOWNED, 0, 0, VIRTIO_DEV_SOUND},
    {DEV_LEAF_UNOWNED, 0, 0, VIRTIO_DEV_9P},
    {DEV_LEAF_UNOWNED, 0, 0, VIRTIO_DEV_SCSI},
    {DEV_LEAF_UNOWNED, 0, 0, VIRTIO_DEV_CONSOLE},
    {DEV_LEAF_UNOWNED, 0, 0, VIRTIO_DEV_BALLOON},
    {DEV_LEAF_UNOWNED, 0, 0, VIRTIO_DEV_VSOCK},
    {DEV_LEAF_UNOWNED, 0, 0, VIRTIO_DEV_FS},
    {DEV_LEAF_UNOWNED, 0, 0, 0}, /* USB xHCI: USB_XHCI_PHYS_RESERVED */
};

/* The l1 indices of the device windows tid owns, written to out[] (at most
 * max entries). Returns how many were written, or 0 for a tid with no device
 * window / a bad tid / a NULL out / max <= 0. Pure catalog scan: the single
 * home for the owned set, consumed by vm_clear_device_leaves() on teardown so
 * the clearing site never hardcodes an index list. */
static inline int dev_leaf_owned_windows(int tid, unsigned char *out, int max)
{
    int i, n = 0;
    if (!out || tid < 0 || tid > (int)T_GUI || max <= 0)
        return 0;
    for (i = 0; i < DEV_LEAVES_MAX; i++)
    { /* bound: DEV_LEAVES_MAX */
        const dev_leaf_desc_t *d = &v2_dev_leaves[i];
        if (d->owner != (uint8_t)tid || d->vpn1 == 0)
            continue;
        if (n >= max)
            break;
        out[n++] = d->vpn1;
    }
    return n;
}

/* R1.4: the live transport page each owner's leaf holds, keyed by the owner
 * and the l1 index the page is wired at. vm_wire_device_leaves() fills one
 * entry per live virtio row; the kick/submit paths scan this table instead of
 * a per-tid slot, so an owner with TWO live transports (gui) is
 * disambiguated by the faulting vpn1 rather than silently overwritten. */
typedef struct
{
    uint8_t owner;    /* tid, or DEV_LEAF_UNOWNED */
    uint8_t vpn1;     /* l1 index the transport page is wired at */
    unsigned long pa; /* the transport page PA, 0 = absent/no device */
} v2_dev_leaf_pa_t;

#define V2_DEV_LEAF_PA_MAX DEV_LEAVES_MAX

/* One live transport page for (owner, vpn1)? Sets *pa and returns 1, else 0.
 * Pure catalog-scan over the recorded table: the one lookup the kick and
 * submit paths share. bound: V2_DEV_LEAF_PA_MAX. */
static inline int dev_leaf_transport_lookup(const v2_dev_leaf_pa_t *m, int owner, int vpn1, unsigned long *pa)
{
    int i;
    if (!m || owner < 0 || owner > (int)T_GUI || vpn1 <= 0 || !pa)
        return 0;
    for (i = 0; i < V2_DEV_LEAF_PA_MAX; i++)
    { /* bound: V2_DEV_LEAF_PA_MAX */
        if (m[i].owner == (uint8_t)owner && m[i].vpn1 == (uint8_t)vpn1 && m[i].pa != 0)
        {
            *pa = m[i].pa;
            return 1;
        }
    }
    return 0;
}

/* How many live transport pages `owner` holds. The submit path needs exactly
 * one: a caller with two (gui: kbd+mouse) cannot name which queue to program
 * without a further argument, so it fails closed. bound: V2_DEV_LEAF_PA_MAX. */
static inline int dev_leaf_transport_count_for(const v2_dev_leaf_pa_t *m, int owner)
{
    int i, n = 0;
    if (!m || owner < 0 || owner > (int)T_GUI)
        return 0;
    for (i = 0; i < V2_DEV_LEAF_PA_MAX; i++)
    { /* bound: V2_DEV_LEAF_PA_MAX */
        if (m[i].owner == (uint8_t)owner && m[i].pa != 0)
            n++;
    }
    return n;
}

/* The one table vm_wire_device_leaves() fills and the kick/submit paths scan.
 * Defined in dev_wire.c; declared here so the pure lookup helpers above are
 * its one documented consumer contract. */
extern v2_dev_leaf_pa_t v2_dev_leaf_pa[V2_DEV_LEAF_PA_MAX];

/* Resolve the single live transport page of `owner`, or 0 when it has none or
 * more than one (ambiguous: fail closed). */
static inline unsigned long dev_leaf_transport_for(const v2_dev_leaf_pa_t *m, int owner)
{
    int i, n = 0;
    unsigned long pa = 0;
    if (!m || owner < 0 || owner > (int)T_GUI)
        return 0;
    for (i = 0; i < V2_DEV_LEAF_PA_MAX; i++)
    { /* bound: V2_DEV_LEAF_PA_MAX */
        if (m[i].owner == (uint8_t)owner && m[i].pa != 0)
        {
            pa = m[i].pa;
            n++;
        }
    }
    return (n == 1) ? pa : 0;
}

static inline int v2_dev_leaf_mapped(const dev_leaf_desc_t *d)
{
    if (!d)
        return 0;
    if (d->owner == DEV_LEAF_UNOWNED)
        return 0;
    if (d->owner > (uint8_t)T_GUI)
        return 0;
    return d->pages != 0;
}

/* Live virtio ids get a tid; everything else stays unmapped (-1). */
static inline int v2_virtio_owner_tid(unsigned id)
{
    switch (id)
    {
    case VIRTIO_DEV_NET:
        return T_NET;
    case VIRTIO_DEV_BLK:
        return T_CRYPTBLK;
    case VIRTIO_DEV_RNG:
        return T_VAULT;
    case VIRTIO_DEV_INPUT:
        return T_GUI;
    default:
        return -1;
    }
}

static inline int v2_dev_leaves_mapped_count(void)
{
    int i, n = 0;
    for (i = 0; i < DEV_LEAVES_MAX; i++)
    { /* bound: DEV_LEAVES_MAX */
        if (v2_dev_leaf_mapped(&v2_dev_leaves[i]))
            n++;
    }
    return n;
}

_Static_assert(DEV_LEAVES_MAX == 18, "keep leaf catalog bounded");

#endif /* V2_DEV_LEAVES_H */
