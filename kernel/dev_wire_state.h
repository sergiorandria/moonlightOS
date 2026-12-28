/*
 * dev_wire_state.h - discovered-leaf PA table, fill cursor and absent zero page.
 *
 * Verbatim split from dev_wire.c; included only by dev_wire.c in the kernel single-TU build.
 */
#ifndef DEV_WIRE_STATE_H
#define DEV_WIRE_STATE_H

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

#endif /* DEV_WIRE_STATE_H */
