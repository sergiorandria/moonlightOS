/* dev_wire.c - R1.2 per-device MMIO leaf wiring (one page per owner).
 *
 * Split out of vm.c (SOLID: keep each S-mode TU <= 500 lines). The leaves
 * (l0_*mmio) are DEFINED in device.c; the owner tables (l1_t) in vm.c.
 * pagetable_init() runs pre-MMU and pre-discovery, so it cannot know which
 * transport each device was found at: each live virtio owner maps EXACTLY
 * ONE page - the transport the kernel discovered for its device - at slot 0
 * of its window, and every other slot stays invalid. kboot calls
 * vm_wire_device_leaves() immediately after device_init() discovers the
 * transports and before the first thread is entered; nothing reaches a
 * device window in between (no thread runs until kboot's enter_thread), and
 * the function fences at the end. The policy helpers (dev_leaf_page_pa,
 * dev_leaf_indices_distinct) live in kernel/dev_leaves.h and are the same
 * ones tests/test_dev_leaves.c drives. */
#include <stdint.h>

#include "dev_leaves.h"
#include "kinternal.h"

/* Kernel-owned all-zero page mapped READ-ONLY into a window whose device was
 * not discovered, so the owner's single identity probe reads zeros and parks
 * without faulting (R1.2 absent-device robustness - the old 8-page scan read
 * mapped-but-unused transports and never faulted). Exactly one page and
 * 4096-aligned, so no other .bss object shares the page: U-mode read-only
 * access can leak nothing but zeros. Zeroed by start.S before kboot; never
 * written. VA==PA because l0_k identity-maps the kernel image region. */
static uint8_t dev_absent_zero_page[4096] __attribute__((aligned(4096)));

/* Fill one owner leaf: slot 0 = the discovered transport page (RW, U), or
 * the read-only zero page when the device is absent; all other slots invalid. */
static void dev_leaf_fill(uint64_t *leaf, unsigned idx)
{
    unsigned long pa = dev_leaf_page_pa(idx); /* 0 for absent/out-of-range */
    for (int k = 0; k < 512; k++)             /* bound: one Sv39 l0 table */
        leaf[k] = 0;
    if (pa != 0)
        leaf[0] = pte_leaf(pa, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    else
        leaf[0] = pte_leaf((unsigned long)(uintptr_t)dev_absent_zero_page, PTE_R | PTE_U | PTE_A);
}

static unsigned dev_transport_idx(const char *name)
{
    int i = dev_transport_index(name);
    return (i < 0) ? (unsigned)DEV_LEAF_ABSENT : (unsigned)i;
}

void vm_wire_device_leaves(void)
{
    unsigned idx[DEV_LEAF_WINDOWS_MAX];
    int distinct;
    /* Discovery order matches the window catalog: net, blk, rng, kbd, mouse. */
    idx[0] = dev_transport_idx("net");
    idx[1] = dev_transport_idx("blk");
    idx[2] = dev_transport_idx("rng");
    idx[3] = dev_transport_idx("kbd");
    idx[4] = dev_transport_idx("mouse");
    /* Boot evidence (ungated): the discovered transport index per owner. */
    kputs("DEVMMIO: idx net=");
    kputdec(idx[0]);
    kputs(" blk=");
    kputdec(idx[1]);
    kputs(" rng=");
    kputdec(idx[2]);
    kputs(" kbd=");
    kputdec(idx[3]);
    kputs(" mouse=");
    kputdec(idx[4]);
    kputs("\n");
    /* R1.2 invariant, fail closed: the five owners' discovered indices must
     * be pairwise distinct (equal indices would map one device page into two
     * owners). On violation map zero pages everywhere so neither owner can
     * touch the device, and print the marker the gate pins ABSENT. */
    distinct = dev_leaf_indices_distinct(idx, DEV_LEAF_WINDOWS_MAX);
    if (distinct)
        kputs("DEVMMIO: owner pages distinct\n");
    else
    {
        kputs("DEVMMIO: owner pages ALIAS\n");
        for (int i = 0; i < DEV_LEAF_WINDOWS_MAX; i++) /* bound: 5 */
            idx[i] = (unsigned)DEV_LEAF_ABSENT;
    }
    dev_leaf_fill(l0_netmmio, idx[0]);
    dev_leaf_fill(l0_blkmmio, idx[1]);
    dev_leaf_fill(l0_rngmmio, idx[2]);
    dev_leaf_fill(l0_kbdmmio, idx[3]);
    dev_leaf_fill(l0_mousemmio, idx[4]);
    /* Wire each leaf into its owner's tables (VPN[1] 5 net/rng, 6 blk,
     * 9 kbd, 10 mouse; each index is otherwise unused in that thread). */
    l1_t[T_NET][5] = pte_table(l0_netmmio);
    l1_t[T_CRYPTBLK][6] = pte_table(l0_blkmmio);
    l1_t[T_VAULT][5] = pte_table(l0_rngmmio);
    l1_t[T_GUI][9] = pte_table(l0_kbdmmio);
    l1_t[T_GUI][10] = pte_table(l0_mousemmio);
    v2_sfence_all();
}
