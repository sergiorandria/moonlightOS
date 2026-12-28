/*
 * device_init_stub.h - serial console route and unowned-device stub routes.
 *
 * Verbatim split from device.c; included only inside device_init in device.c. Not standalone: uses device_init scope.
 */
#ifndef DEVICE_INIT_STUB_H
#define DEVICE_INIT_STUB_H

/* Serial console input (UART0): on the x86 appliance the payload's stdio is
 * the host console/VT, and QEMU forwards those bytes to the guest's 16550.
 * Binding UART0 to the GUI thread with its own badge means a machine with no
 * GPU, no SDL and no VNC client still has a keyboard: the driver turns RX
 * bytes into the same MSG_GUI_KEY_EVENT stream virtio-input produces. The
 * kernel owns only the PLIC line and the leaf; IER/LSR/RBR stay in userspace.
 * QEMU with no serial backend simply never raises IRQ 10. */
irq_plic_enable(UART0_IRQ);
irq_bind_or_report(UART0_IRQ, IRQ_KIND_INPUT, SERIAL_IRQ_BIT);
kputs("INPUT: serial console bound\n");
/* Known-but-unowned virtio devices: record a STUB route so a stray
 * IRQ completes without waking anyone. Do not PLIC-enable and do not
 * map a U-leaf — no owner tid until V2_CAP_THREADS grows. */
{
    int ti;
    for (ti = 0; ti < VIRTIO_NTRANSPORTS; ti++)
    { /* bound: 8 */
        volatile uint32_t *tr = virtio_transport(ti);
        uint32_t irq = virtio_ident_irq((unsigned)ti);
        uint32_t id;
        if (!virtio_ident_present(tr[0], tr[1]))
            continue;
        id = tr[2];
        if (!v2_virtio_dev_known(id) || v2_virtio_owner_tid(id) >= 0)
            continue;
        irq_bind_or_report(irq, IRQ_KIND_STUB, 0);
    }
}

#endif /* DEVICE_INIT_STUB_H */
