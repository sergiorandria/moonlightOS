/*
 * device_leaves.h - MMIO leaf tables and modern virtio transport scan.
 *
 * Verbatim split from device.c; included only by device.c in the kernel single-TU build. Not standalone: shares discovered IRQ state from device_state.h.
 */
#ifndef DEVICE_LEAVES_H
#define DEVICE_LEAVES_H

/* R1.2 MMIO leaves: one page per owner, filled by vm_wire_device_leaves()
 * after discovery. Slot 0 holds the owner's discovered transport page
 * (VIRTIO0_BASE + idx*0x1000); every other slot stays invalid. A device
 * that was not discovered gets a kernel read-only zero page at slot 0
 * instead, so the driver's identity probe reads zeros and parks without
 * faulting. These tables are DEFINED here; the l1 wiring is in
 * vm.c/dev_wire.c. */
uint64_t l0_netmmio[512] __attribute__((aligned(4096)));
uint64_t l0_blkmmio[512] __attribute__((aligned(4096)));
uint64_t l0_rngmmio[512] __attribute__((aligned(4096)));
uint64_t l0_kbdmmio[512] __attribute__((aligned(4096)));
uint64_t l0_mousemmio[512] __attribute__((aligned(4096)));
uint64_t l0_uartmmio[512] __attribute__((aligned(4096))); /* UART0 serial input */
/* Goldfish RTC (wall clock), READ-ONLY into the display server: the tray
 * reads TIME_LOW/HIGH, and a store faults instead of reprogramming an alarm. */
uint64_t l0_rtcmmio[512] __attribute__((aligned(4096)));
uint64_t l0_guifb[512] __attribute__((aligned(4096)));
/* S4g: the back frame's window. Page granular (not megapage): the second
 * frame starts at VRAM + 1,920,000, which is page- but not 2 MB-aligned. */
uint64_t l0_guifb2[512] __attribute__((aligned(4096)));
uint64_t l0_guiecam[512] __attribute__((aligned(4096)));

/* One transport register block: transports are consecutive pages at
 * VIRTIO0_BASE (magic/version/device-id in the first three words). */
static volatile uint32_t *virtio_transport(int idx)
{
    return (volatile uint32_t *)(v2_virtio_base_v + (unsigned long)idx * DEV_LEAF_STRIDE);
}

/* IRQ of the first modern (version-2) transport whose device id matches,
 * skipping the first `skip` matches (virtio-input uses dev id 18 for BOTH
 * keyboard and mouse). QEMU attaches backends last-first, so scanning for
 * the identity is the policy, not assuming an index. Returns the IRQ (1+ti)
 * or VIRTIO_IRQ_NOT_FOUND, so a miss leaves the handler matching nothing. */
static uint32_t virtio_find(uint32_t dev_id, int skip)
{
    for (int ti = 0; ti < VIRTIO_NTRANSPORTS; ti++)
    { /* bound: 8 */
        volatile uint32_t *tr = virtio_transport(ti);
        if (!virtio_ident_match(tr[0], tr[1], tr[2], dev_id))
            continue;
        if (skip > 0)
        {
            skip--;
            continue;
        }
        return (uint32_t)(1 + ti);
    }
    return VIRTIO_IRQ_NOT_FOUND;
}

#endif /* DEVICE_LEAVES_H */
