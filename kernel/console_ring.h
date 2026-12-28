/*
 * console_ring.h - BSS log ring, capture choke point and snapshot.
 *
 * Verbatim split from console.c; included only by console.c in the
 * kernel single-TU build. Not standalone: shares SBI helper, log
 * ring and boot-log flag defined in earlier unity headers.
 */
#ifndef CONSOLE_RING_H
#define CONSOLE_RING_H

/* Kernel log ring: every character the serial console emits is also
 * retained in a fixed BSS ring (oldest bytes overwritten, drop count
 * kept), so post-mortem faults/deadlock dumps survive after the fact
 * and `dmesg` can drain them (V2_INV_KLOG). Capture is at sbi_putchar,
 * the single choke point all kputs/kputdec/klog paths funnel through.
 * Single hart: appends are plain BSS stores; trap-context interleaving
 * can only interleave bytes of concurrent dumps, never corrupt the ring. */
#define V2_KLOG_RING_SIZE 8192u
static char klog_ring[V2_KLOG_RING_SIZE];
static unsigned long klog_ring_head;  /* next write index */
static unsigned long klog_ring_len;   /* bytes currently retained */
static unsigned long klog_ring_dropped;

void sbi_putchar(char c)
{
    klog_ring[klog_ring_head] = c;
    klog_ring_head = (klog_ring_head + 1) % V2_KLOG_RING_SIZE;
    if (klog_ring_len < V2_KLOG_RING_SIZE)
        klog_ring_len++;
    else
        klog_ring_dropped++;
    sbi_ecall(SBI_CONSOLE_PUTCHAR, 0, (long)(unsigned char)c, 0, 0);
}

/* Copy the retained log oldest-first into dst (cap bytes). Returns the
 * byte count written (<= cap and <= retained). */
unsigned long klog_ring_snapshot(char *dst, unsigned long cap)
{
    unsigned long n = klog_ring_len < cap ? klog_ring_len : cap;
    unsigned long start = (klog_ring_head + V2_KLOG_RING_SIZE - klog_ring_len) % V2_KLOG_RING_SIZE;
    unsigned long i;
    if (!dst)
        return 0;
    for (i = 0; i < n; i++) /* bound: V2_KLOG_RING_SIZE */
        dst[i] = klog_ring[(start + i) % V2_KLOG_RING_SIZE];
    return n;
}

unsigned long klog_ring_dropped_count(void) { return klog_ring_dropped; }

#endif /* CONSOLE_RING_H */
