/*
 * device_init_input.h - RNG and virtio-input discovery and route binding.
 *
 * Verbatim split from device.c; included only inside device_init in device.c. Not standalone: uses device_init scope.
 */
#ifndef DEVICE_INIT_INPUT_H
#define DEVICE_INIT_INPUT_H

/* virtio-rng (vault, tid 8): identity discovery only (magic/version/id).
 * No PLIC enable and no IRQ route - the vault owns no IRQ line and polls
 * its own used ring, so RNG_IRQ_BIT_RESERVED stays reserved. The recorded
 * index is consumed solely by vm_wire_device_leaves() for tid 8's leaf. */
rng_virtio_irq = virtio_find((uint32_t)VIRTIO_DEV_RNG, 0);
/* S4c VirtIO input discovery: mouse (first dev-18) and keyboard
 * (second dev-18). VirtIO-input spec uses device ID 18 for all input
 * devices; the subtype (config.subsel) distinguishes keyboard=1 vs
 * mouse=2 vs tablet=3. QEMU virtio-keyboard-device and
 * virtio-mouse-device both present as dev-18. Simplified discovery:
 * QEMU attaches backends last-first, so in scan order the LAST-listed
 * input device comes first: with `-device ...keyboard... -device
 * ...mouse...` the mouse is the first dev-18 and the keyboard the
 * second (Task 4 measured: keypresses claim 1+ti of the SECOND
 * dev-18; a config.subsel read would remove the order assumption).
 * IRQ = 1+ti as usual; none found leaves kbd/mouse_virtio_irq at
 * 0xFFFFFFFF (handler matches nothing, fail-closed: no input but
 * boot proceeds). */
{
    /* First dev-18 in scan order is the mouse, the second the keyboard. */
    mouse_virtio_irq = virtio_find((uint32_t)VIRTIO_DEV_INPUT, 0);
    kbd_virtio_irq = virtio_find((uint32_t)VIRTIO_DEV_INPUT, 1);
}
if (kbd_virtio_irq != VIRTIO_IRQ_NOT_FOUND)
{
    irq_plic_enable(kbd_virtio_irq);
    irq_bind_or_report(kbd_virtio_irq, IRQ_KIND_INPUT, KBD_IRQ_BIT);
    kputs("INPUT: kbd found\n");
}
if (mouse_virtio_irq != VIRTIO_IRQ_NOT_FOUND)
{
    irq_plic_enable(mouse_virtio_irq);
    irq_bind_or_report(mouse_virtio_irq, IRQ_KIND_INPUT, MOUSE_IRQ_BIT);
    kputs("INPUT: mouse found\n");
}

#endif /* DEVICE_INIT_INPUT_H */
