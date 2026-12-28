/*
 * dma_window_io.h - frame-pool memory accessors and descriptor writer.
 *
 * Verbatim split from dma_window.c; included only by dma_window.c
 * in the kernel single-TU build. Not standalone: shares queue
 * records and device helpers defined in earlier unity headers.
 */
#ifndef DMA_WINDOW_IO_H
#define DMA_WINDOW_IO_H

/* Frame-pool memory is identity-mapped S-only via l0_frames, so a frame PA is
 * directly addressable here (same pattern as frame_zero/v2_real_write). */
static uint16_t dma_rd16(unsigned long pa)
{
    return *(volatile uint16_t *)(uintptr_t)pa;
}

static void dma_wr16(unsigned long pa, uint16_t v)
{
    *(volatile uint16_t *)(uintptr_t)pa = v;
}

static void dma_wr32(unsigned long pa, uint32_t v)
{
    *(volatile uint32_t *)(uintptr_t)pa = v;
}

/* Write one 16-byte split-ring descriptor (addr/len/flags/next) into the
 * caller's ring frame. */
static void dma_wr_desc(unsigned long pa, const v2_dma_ring_entry_t *e)
{
    volatile v2_dma_ring_entry_t *d = (volatile v2_dma_ring_entry_t *)(uintptr_t)pa;
    d->addr = e->addr;
    d->len = e->len;
    d->flags = e->flags;
    d->next = e->next;
}

#endif /* DMA_WINDOW_IO_H */
