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
 * dev_leaf_fill, dev_leaf_indices_distinct) live in kernel/dev_leaves.h and
 * are the same ones tests/test_dev_leaves.c drives. */
#include <stdint.h>

#include "dev_leaves.h"
#include "dma_window.h"
#include "kinternal.h"

/* R1.4: the discovered transport page wired into each owner's window (0 =
 * absent), keyed by owner + l1 index (dev_leaves.h). Read by the
 * read-only-leaf kick handler and the submit path (dma_window.c) so the
 * kernel - never the driver - reaches the device registers. */
v2_dev_leaf_pa_t v2_dev_leaf_pa[V2_DEV_LEAF_PA_MAX];

/* Next free slot in v2_dev_leaf_pa (reset per vm_wire_device_leaves call). */
static int leaf_pa_n;

/* Kernel-owned all-zero page mapped READ-ONLY into a window whose device was
 * not discovered, so the owner's single identity probe reads zeros and parks
 * without faulting (R1.2 absent-device robustness - the old 8-page scan read
 * mapped-but-unused transports and never faulted). Exactly one page and
 * 4096-aligned, so no other .bss object shares the page: U-mode read-only
 * access can leak nothing but zeros. Zeroed by start.S before kboot; never
 * written. VA==PA because l0_k identity-maps the kernel image region. */
static uint8_t dev_absent_zero_page[4096] __attribute__((aligned(4096)));

/* Install one owner leaf from the header's slot policy (dev_leaf_fill): the
 * discovered transport page at slot 0, or - when no transport was discovered -
 * the kernel's read-only zero page at slot 0, so the owner's single identity
 * probe reads zeros and parks without faulting. dev_leaf_fill zeroes every
 * other slot, so slot 0 is the ONLY valid entry: the policy is shared with
 * tests/test_dev_leaves.c (never a TU-local copy). An owner whose driver no
 * longer programs its own queue (dev_leaf_readonly_owner, R1.4) gets the
 * transport page READ-ONLY instead, so any store faults to the kernel. */
static unsigned long dev_leaf_install(uint64_t *leaf, unsigned idx, int tid, unsigned vpn1)
{
    unsigned long pa = dev_leaf_fill(leaf, idx); /* 0 = no device discovered */
    if (pa == 0)
        leaf[0] = pte_leaf((uint64_t)(uintptr_t)dev_absent_zero_page, PTE_R | PTE_U | PTE_A);
    else if (dev_leaf_readonly_owner(tid))
        leaf[0] = pte_leaf((uint64_t)pa, PTE_R | PTE_U | PTE_A); /* R1.4: stores fault */
    else
        leaf[0] = pte_leaf((uint64_t)pa, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    /* R1.4: record the live transport page the kernel wired here, so the
     * read-only-leaf kick and the submit path resolve (owner, vpn1) -> PA. */
    if (pa != 0 && leaf_pa_n < V2_DEV_LEAF_PA_MAX)
    {
        v2_dev_leaf_pa[leaf_pa_n].owner = (uint8_t)tid;
        v2_dev_leaf_pa[leaf_pa_n].vpn1 = (uint8_t)vpn1;
        v2_dev_leaf_pa[leaf_pa_n].pa = pa;
        leaf_pa_n++;
    }
    return pa;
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
    leaf_pa_n = 0; /* R1.4: rebuild the (owner, vpn1) -> PA table below */
    dev_leaf_install(l0_netmmio, idx[0], T_NET, 5u);
    dev_leaf_install(l0_blkmmio, idx[1], T_CRYPTBLK, 6u);
    dev_leaf_install(l0_rngmmio, idx[2], T_VAULT, 5u);
    dev_leaf_install(l0_kbdmmio, idx[3], T_GUI, 9u);
    dev_leaf_install(l0_mousemmio, idx[4], T_GUI, 10u);
    /* UART0 serial-input window for the GUI thread: l1_t[10][3] = UVA
     * 0x80600000. This is a fixed platform page, not a virtio transport, so
     * it uses the non-virtio slot policy and is deliberately NOT recorded in
     * v2_dev_leaf_pa (that table names DMA-window transports). RW: the driver
     * writes IER and reads IIR/LSR/RBR. */
    {
        unsigned long upa = dev_leaf_fill_pa(l0_uartmmio, (unsigned long)UART_MMIO_PHYS);
        if (upa != 0)
            l0_uartmmio[0] = pte_leaf((uint64_t)upa, PTE_R | PTE_W | PTE_U | PTE_A | PTE_D);
    }
    /* Goldfish RTC page for the display server's tray clock: l1_t[10][15] =
     * UVA 0x81E00000. READ-ONLY (R|U, no W): the clock is an observation, so
     * a store - an alarm write or a stray pointer - faults to the kernel
     * instead of moving the machine's time. A platform page like UART0, not a
     * virtio transport, so it stays out of v2_dev_leaf_pa. */
    {
        unsigned long rpa = dev_leaf_fill_pa(l0_rtcmmio, (unsigned long)RTC_MMIO_PHYS);
        if (rpa != 0)
            l0_rtcmmio[0] = pte_leaf((uint64_t)rpa, PTE_R | PTE_U | PTE_A);
    }
    /* Wire each leaf into its owner's tables (VPN[1] 5 net/rng, 6 blk,
     * 3 UART, 9 kbd, 10 mouse; each index is otherwise unused in that thread). */
    l1_t[T_NET][5] = pte_table(l0_netmmio);
    l1_t[T_CRYPTBLK][6] = pte_table(l0_blkmmio);
    l1_t[T_VAULT][5] = pte_table(l0_rngmmio);
    l1_t[T_GUI][3] = pte_table(l0_uartmmio);
    l1_t[T_GUI][9] = pte_table(l0_kbdmmio);
    l1_t[T_GUI][10] = pte_table(l0_mousemmio);
    l1_t[T_GUI][15] = pte_table(l0_rtcmmio); /* tray clock (read-only) */
    v2_sfence_all();
}
