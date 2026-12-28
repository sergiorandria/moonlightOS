/*
 * device_lookup.h - transport index lookup by device name.
 *
 * Verbatim split from device.c; included only by device.c in the kernel single-TU build.
 */
#ifndef DEVICE_LOOKUP_H
#define DEVICE_LOOKUP_H

/* Bounded identity compare for dev_transport_index: names are internal
 * fixed literals ("net","blk","rng","kbd","mouse"), never user input. */
static int dev_name_eq(const char *a, const char *b)
{
    int i;
    for (i = 0; a[i] != '\0' && b[i] != '\0'; i++) /* bound: literal length */
        if (a[i] != b[i])
            return 0;
    return a[i] == b[i];
}

/* dev_transport_index: the discovered transport index (0..VIRTIO_NTRANSPORTS-1)
 * for a device name, or -1 when it was not found. Reads only the IRQ word
 * recorded by device_init; it probes no MMIO and implies no IRQ route. */
int dev_transport_index(const char *name)
{
    uint32_t irq;
    if (!name)
        return -1;
    if (dev_name_eq(name, "net"))
        irq = net_virtio_irq;
    else if (dev_name_eq(name, "blk"))
        irq = blk_virtio_irq;
    else if (dev_name_eq(name, "rng"))
        irq = rng_virtio_irq;
    else if (dev_name_eq(name, "kbd"))
        irq = kbd_virtio_irq;
    else if (dev_name_eq(name, "mouse"))
        irq = mouse_virtio_irq;
    else
        return -1;
    if (irq == VIRTIO_IRQ_NOT_FOUND)
        return -1;
    return (int)(irq - 1u);
}

#endif /* DEVICE_LOOKUP_H */
