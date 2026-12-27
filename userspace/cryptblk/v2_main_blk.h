/*
 * v2_main_blk.h - virtio-blk driver, DMA request path and sector AEAD.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the
 * cryptblk single-TU build. Not standalone: relies on headers and
 * helpers included before its include site.
 */
#ifndef V2_MAIN_BLK_H
#define V2_MAIN_BLK_H

static uint64_t u_rdtime(void)
{
    uint64_t t;
    asm volatile("rdtime %0" : "=r"(t));
    return t;
}

static void blk_fence(void)
{
    asm volatile("fence iorw,iorw" ::: "memory");
}

static uint32_t blk_r(volatile uint32_t *regs, uint32_t off)
{
    return *(volatile uint32_t *)((uintptr_t)regs + off);
}

static void blk_w(volatile uint32_t *regs, uint32_t off, uint32_t v)
{
    *(volatile uint32_t *)((uintptr_t)regs + off) = v;
}

static void blk_st64le(uint8_t *p, uint64_t v)
{
    unsigned i;
    for (i = 0; i < 8; i++) /* bound: 8 */
        p[i] = (uint8_t)(v >> (8 * i));
}

static void blk_st32le(uint8_t *p, uint32_t v)
{
    unsigned i;
    for (i = 0; i < 4; i++) /* bound: 4 */
        p[i] = (uint8_t)(v >> (8 * i));
}

/* Confirm the discovered blk transport. The kernel maps EXACTLY the
 * virtio-blk transport page it found at boot at BLK_UVA (R1.2), so this is
 * a one-page identity check (magic + version 2 + blk device id), not a
 * scan; iteration 2 would read an unmapped page. Returns the page or 0. */
static volatile uint32_t *blk_find(void)
{
    volatile uint32_t *r = (volatile uint32_t *)BLK_UVA;
    if (blk_r(r, BLK_R_MAGIC) != BLK_MAGIC_VAL)
        return 0;
    if (blk_r(r, BLK_R_VERSION) != 2u)
        return 0;
    if (blk_r(r, BLK_R_DEVICE_ID) != BLK_DEV_BLK)
        return 0;
    return r;
}

/* Fail-closed helper: the disk never came up. */
static void blk_no_disk(void)
{
    u_park();
}

/* One 512B request: 3-desc chain (header, data, status) on queue 0.
 * data_va is the caller's DMA staging byte (inside the DMA_D frame);
 * is_write: 1 = OUT (device reads), 0 = IN (device writes).
 * Returns 0 on device-ok completion, -1 on any failure (timeout, badge
 * miss, device status). Completion is the used-ring advance with an
 * rdtime deadline + V2_YIELD between polls (never a spin), then a single
 * V2_WAIT consuming the kernel IRQ badge. */
static int blk_req512(crypt_state_t *st, uint64_t lba, int is_write)
{
    volatile uint32_t *regs = st->regs;
    uint8_t *qf = (uint8_t *)CRYPT_DMA_Q_VA;
    volatile struct blk_used *us = (volatile struct blk_used *)(qf + 512);
    uint8_t *hdr = qf + 1024;
    volatile uint8_t *status = (volatile uint8_t *)(qf + 1040);
    v2_dma_desc_t desc[3];
    uint64_t t0;
    int done = 0;
    long p;
    long bits;
    uint32_t isr;

    if (!regs)
        return -1;
    /* Header: type, reserved, sector (LE). */
    blk_st32le(hdr, is_write ? BLK_T_OUT : BLK_T_IN);
    blk_st32le(hdr + 4, 0);
    blk_st64le(hdr + 8, lba);
    *status = 0xFF;
    /* Name the three device-visible buffers as (vpn, off, len, dir) in OUR
     * VSpace: the request header and status byte live in the ring frame past
     * its metadata (offset >= 1024), the data in the D frame. The kernel
     * validates each against our mappings, writes the descriptor chain +
     * available entry into the ring frame, programs the queue from its own
     * records, and kicks (R1.4). We never write a queue register. */
    desc[0].vpn = CRYPT_DMA_Q_VPN;
    desc[0].off = 1024u;
    desc[0].len = 16u;
    desc[0].dir = V2_DMA_DIR_TO_DEV;
    desc[1].vpn = CRYPT_DMA_D_VPN;
    desc[1].off = 0u;
    desc[1].len = 512u;
    desc[1].dir = is_write ? V2_DMA_DIR_TO_DEV : V2_DMA_DIR_FROM_DEV;
    desc[2].vpn = CRYPT_DMA_Q_VPN;
    desc[2].off = 1040u;
    desc[2].len = 1u;
    desc[2].dir = V2_DMA_DIR_FROM_DEV;
    blk_fence();
    if (u_invoke(V2_INV_DMA_SUBMIT, (long)desc, 3L, (long)CRYPT_DMA_Q_VPN) != 0)
        return -1; /* kernel denied the submit (ownership/bounds): fail closed */
    st->disk_io++;

    t0 = u_rdtime();
    for (p = 0; p < 2000000L; p++) { /* bound: BLK_POLL_BOUND */
        if (us->idx == (uint16_t)(st->expect_used + 1u)) {
            done = 1;
            break;
        }
        u_yield();
        if (u_rdtime() - t0 > (uint64_t)BLK_IRQ_TIMEOUT_TICKS)
            break;
    }
    if (!done)
        return -1;
    /* Interrupt ack: the store faults to the kernel (read-only leaf), which
     * re-reads INTERRUPT_STATUS, writes IACK, and skips the emulated store
     * (kernel/dma_window.c dma_leaf_store_kick). The read here is allowed. */
    isr = blk_r(regs, BLK_R_ISTATUS);
    if (isr)
        blk_w(regs, BLK_R_IACK, isr);
    blk_fence();
    bits = u_wait();
    if ((bits & BLK_IRQ_BIT) == 0)
        return -1; /* completion unconfirmed: fail closed */
    /* Multi-descriptor chain discipline: a request chain owns the descriptor
     * table and starts at desc 0 (the window admits it only into an idle
     * queue), so the used entry for this op names desc 0 and lands in slot
     * expect_used % 16. */
    if (us->ring[st->expect_used % 16u].id != 0u)
        return -1;
    if (*status != 0)
        return -1;
    st->expect_used++;
    return 0;
}

/* 512B x 8 glue: 4K sector s lives at 512B LBAs s*8+k with byte k*512
 * inside the sector (layout_blk_off). Bounds: s < capacity/8 (exact:
 * s*8+7 < capacity with no overflow for the small demo sectors). */
static int blk4k_read(crypt_state_t *st, unsigned long s, uint8_t *out)
{
    unsigned k;
    unsigned long off;
    uint8_t *df = (uint8_t *)CRYPT_DMA_D_VA;
    unsigned long i;
    if (!st || !out)
        return -1;
    if (st->capacity == 0 || s >= (unsigned long)(st->capacity / 8UL))
        return -1;
    for (k = 0; k < 8; k++) { /* bound: 8 (sub-sectors) */
        uint64_t lba = (uint64_t)s * 8u + (uint64_t)k;
        if (layout_blk_off(k, &off) != 0)
            return -1;
        if (blk_req512(st, lba, 0) != 0)
            return -1;
        for (i = 0; i < 512; i++) /* bound: 512 */
            out[off + i] = df[i];
    }
    return 0;
}

/* Mirror of blk4k_read for writes (same glue, same bounds). */
static int blk4k_write(crypt_state_t *st, unsigned long s, const uint8_t *in)
{
    unsigned k;
    unsigned long off;
    uint8_t *df = (uint8_t *)CRYPT_DMA_D_VA;
    unsigned long i;
    if (!st || !in)
        return -1;
    if (st->capacity == 0 || s >= (unsigned long)(st->capacity / 8UL))
        return -1;
    for (k = 0; k < 8; k++) { /* bound: 8 (sub-sectors) */
        uint64_t lba = (uint64_t)s * 8u + (uint64_t)k;
        if (layout_blk_off(k, &off) != 0)
            return -1;
        for (i = 0; i < 512; i++) /* bound: 512 */
            df[i] = in[off + i];
        if (blk_req512(st, lba, 1) != 0)
            return -1;
    }
    return 0;
}

/* ---- Sector layer: AEAD under the VMK with sector-bound nonce/AD. ---- */

#define CR_EIO (-5L)       /* tag mismatch / auth failure */
#define CR_LOCKED (-6L)    /* no VMK loaded */
#define CR_NOTFOUND (-7L)  /* owner mismatch or unknown name (no oracle) */
#define CR_NOSPC (-8L)     /* extent/file/fd exhaustion */

static void sec_nonce(unsigned long s, uint8_t n[12])
{
    n[0] = 83; /* 'S' */
    n[1] = 69; /* 'E' */
    n[2] = 67; /* 'C' */
    n[3] = 84; /* 'T' */
    blk_st64le(n + 4, (uint64_t)s);
}

static void sec_ad(unsigned long s, uint8_t ad[14])
{
    ad[0] = 83;  /* 'S' */
    ad[1] = 69;  /* 'E' */
    ad[2] = 67;  /* 'C' */
    ad[3] = 84;  /* 'T' */
    ad[4] = 79;  /* 'O' */
    ad[5] = 82;  /* 'R' */
    blk_st64le(ad + 6, (uint64_t)s);
}

/* Tag-sector location for data sector s (bounds-checked against the
 * device capacity like any data sector). */
static int sec_tag_loc(crypt_state_t *st, unsigned long s,
                       unsigned long *ts, unsigned long *slot)
{
    unsigned long tsec, tslot;
    if (!st || !ts || !slot)
        return -1;
    if (layout_tag_loc(s, &tsec, &tslot) != 0)
        return -1;
    tsec += CR_TAG_BASE;
    if (st->capacity == 0 || tsec >= (unsigned long)(st->capacity / 8UL))
        return -1;
    if (tslot >= 256UL)
        return -1;
    *ts = tsec;
    *slot = tslot;
    return 0;
}

/* sec_write(s, pt4096): seal in place in st->io, write data sector,
 * then read-modify-write the tag sector (data first, tag second).
 * Requires the VMK. Returns 0 ok, CR_LOCKED, or -1. */
static long sec_write(crypt_state_t *st, unsigned long s, const uint8_t *pt)
{
    uint8_t nonce[12];
    uint8_t ad[14];
    uint8_t tag[16];
    unsigned long ts, slot;
    unsigned long i;
    if (!st || !pt)
        return -1;
    if (!st->vmk_valid)
        return CR_LOCKED;
    for (i = 0; i < 4096; i++) /* bound: 4096 */
        st->io[i] = pt[i];
    sec_nonce(s, nonce);
    sec_ad(s, ad);
    if (aead_seal(st->vmk, nonce, ad, sizeof(ad), st->io, 4096, st->io, tag) != 0) {
        crypt_wipe(st->io, CR_IO_SZ);
        crypt_wipe(tag, sizeof(tag));
        return -1;
    }
    if (blk4k_write(st, s, st->io) != 0) {
        crypt_wipe(st->io, CR_IO_SZ);
        crypt_wipe(tag, sizeof(tag));
        return -1;
    }
    if (sec_tag_loc(st, s, &ts, &slot) != 0) {
        crypt_wipe(st->io, CR_IO_SZ);
        crypt_wipe(tag, sizeof(tag));
        return -1;
    }
    if (blk4k_read(st, ts, st->io) != 0) {
        crypt_wipe(st->io, CR_IO_SZ);
        crypt_wipe(tag, sizeof(tag));
        return -1;
    }
    for (i = 0; i < 16; i++) /* bound: 16 */
        st->io[slot * 16UL + i] = tag[i];
    crypt_wipe(tag, sizeof(tag));
    if (blk4k_write(st, ts, st->io) != 0) {
        crypt_wipe(st->io, CR_IO_SZ);
        return -1;
    }
    crypt_wipe(st->io, CR_IO_SZ);
    return 0;
}

/* sec_read(s, out4096): read data + tag sectors, AEAD-open into out
 * (in place via st->io). Tag mismatch => EIO + zeroed out, never partial
 * plaintext. Requires the VMK. Returns 0 ok, CR_LOCKED, CR_EIO, or -1. */
static long sec_read(crypt_state_t *st, unsigned long s, uint8_t *out)
{
    uint8_t nonce[12];
    uint8_t ad[14];
    uint8_t tag[16];
    unsigned long ts, slot;
    unsigned long i;
    if (!st || !out)
        return -1;
    if (!st->vmk_valid)
        return CR_LOCKED;
    if (sec_tag_loc(st, s, &ts, &slot) != 0)
        return -1;
    if (blk4k_read(st, ts, st->io) != 0)
        return -1;
    for (i = 0; i < 16; i++) /* bound: 16 */
        tag[i] = st->io[slot * 16UL + i];
    if (blk4k_read(st, s, st->io) != 0) {
        crypt_wipe(tag, sizeof(tag));
        return -1;
    }
    sec_nonce(s, nonce);
    sec_ad(s, ad);
    /* aead_open wipes st->io itself on mismatch; mirror the wipe to out
     * (out may alias st->io or be a caller buffer). */
    if (aead_open(st->vmk, nonce, ad, sizeof(ad), st->io, 4096, tag, st->io) != 0) {
        crypt_wipe(tag, sizeof(tag));
        for (i = 0; i < 4096; i++) /* bound: 4096 */
            out[i] = 0;
        return CR_EIO;
    }
    crypt_wipe(tag, sizeof(tag));
    for (i = 0; i < 4096; i++) /* bound: 4096 */
        out[i] = st->io[i];
    /* Scratch hygiene, alias-aware: callers may pass st->io itself as out
     * (in-place sector use); wiping unconditionally would destroy the
     * just-delivered plaintext. */
    if (out != st->io)
        crypt_wipe(st->io, CR_IO_SZ);
    return 0;
}

#endif /* V2_MAIN_BLK_H */
