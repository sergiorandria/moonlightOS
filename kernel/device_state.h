/*
 * device_state.h - discovered IRQ records and route-binding report helper.
 *
 * Verbatim split from device.c; included only by device.c in the kernel single-TU build.
 */
#ifndef DEVICE_STATE_H
#define DEVICE_STATE_H

/* S3 Phase-2 NIC: virtio-net on an MMIO transport (riscv-virt standard
 * layout: 8 transports at 0x10001000+i*0x1000, IRQ 1+i). Measured on the
 * pinned QEMU: transports default to legacy mode (fixed with
 * -global virtio-mmio.force-legacy=off on the QEMU cmdline) and backends
 * attach last-first, so the NIC is NOT assumed at transport 0: kboot
 * scans for the modern (version-2) net device (device id 1) and records
 * its IRQ, and vm_wire_device_leaves maps ONLY that discovered transport
 * page into tid 6's single-page leaf (R1.2).
 * PLIC regs below name both hart-0 context sets (M + S); the S-context
 * set signals S-mode directly (the path that delivers on the pinned
 * QEMU), the M-context set is programmed identically as a fallback.
 * Constants live in platform.h (PLIC, virtio IDs, notify bits). */
uint32_t net_virtio_irq = VIRTIO_IRQ_NOT_FOUND;
uint32_t blk_virtio_irq = VIRTIO_IRQ_NOT_FOUND;
/* virtio-rng (vault, tid 8): identity discovery ONLY. The vault owns no IRQ
 * line, so no PLIC enable and no IRQ route are made for RNG; the kernel
 * records the transport index solely so vm_wire_device_leaves can map tid
 * 8's single-page R1.2 leaf. */
uint32_t rng_virtio_irq = VIRTIO_IRQ_NOT_FOUND;
/* S4c input IRQs: Task 3 discovery fills these (first dev-18 = mouse, second
 * = kbd); the Task 3 handler + PLIC setup are the real consumers. */
uint32_t kbd_virtio_irq = VIRTIO_IRQ_NOT_FOUND;
uint32_t mouse_virtio_irq = VIRTIO_IRQ_NOT_FOUND;

/* D4: a rejected route silently leaves a device unserviced. All callers
 * below bind pairs the mechanism accepts, so a failure means the table is
 * full or discovery produced a bad source; report it instead of dropping
 * the error on the floor. */
static void irq_bind_or_report(uint32_t irq, uint8_t kind, uint64_t bits)
{
    if (irq_bind_service(irq, kind, bits) != 0)
    {
        kputs("IRQ: bind failed irq=");
        kputdec((unsigned long)irq);
        kputs("\n");
    }
}

#endif /* DEVICE_STATE_H */
