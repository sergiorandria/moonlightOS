/*
 * v2_main_rng.h - virtio-rng bind/read, RANDOM service state and ecall helpers.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the
 * vault single-TU build. Not standalone: relies on headers and
 * helpers included before its include site.
 */
#ifndef V2_MAIN_RNG_H
#define V2_MAIN_RNG_H

/* ---- Task-3 RNG bind + mixer + RANDOM service ----
 * Transport: virtio-rng on an MMIO transport. The kernel maps EXACTLY the
 * virtio-rng transport page it discovered at boot at RNG_UVA (R1.2; the
 * tid-8 U-leaf at VPN[1]=5, UVA 0x80A00000), so the bind confirms that one
 * page with an identity read (magic + device-ID) instead of scanning. If no
 * rng transport was discovered the kernel maps a read-only zero page here,
 * so the probe reads zeros and the bind returns 0 without faulting. The rng
 * device has no BAR/LFB, so the bind is magic + device-ID only.
 *
 * DIVERGENCE from rng_scan.h (ledger b): rng_scan.h names the PA window
 * (VIRTIO_MMIO_BASE 0x10000000, stride 0x2000), but U-mode cannot
 * address PA. The readable base below is ALWAYS the mapped RNG UVA
 * window - now a single 4K page at RNG_UVA, not an 8-page scan.
 *
 * Magic (ledger a): VIRTIO_MAGIC_VAL ("virt") lives in rng_scan.h
 * and is probed here; no TU-local duplicate.
 *
 * RANDOM_REQ [11, nonce, 0, 0] arrives as its own tag (11), NOT as a
 * T_DELIVER, so its arm sits BEFORE the deliver gate below (after the
 * T_CALL DENY-direct arm). Allowlist is cryptblk qube7-only
 * (sqb != 7 -> R_DENY), mirroring the old GUI qube0-only deliver gate
 * (that code lived in userspace/gui/v2_main.c, removed in the GUI
 * restructure; the pattern survives here). The shipped boot places vault
 * in qube 6 and cryptblk in qube 7 (kernel/kboot.c qube_of[]), so this
 * arm is reachable; it is exercised by the cryptblk boot seam. On success
 * the 32B device sample is mixed with rdtime + service_delta via
 * rng_mix_ok and reseeds this ELF's production DRBG (kdf_production.h
 * single owner, drbg_reseed_production with 256 claimed bits); the reply
 * is four fresh DRBG words, or [-1] = DENY.
 *
 * service_delta note: the brief assumes an IRQ path, but the vault owns no
 * IRQ line (the kernel raises notify bits only for tids 6/9), so
 * rng_last_t tracks the last RANDOM service time (boot rdtime on the
 * first request); the delta is fresh rdtime per request, not IRQ jitter.
 */
#define RNG_TID 8
#define RNG_EP 8
#define RANDOM_REQ 11
#define ENTROPY_REQ 12
#define R_DENY (-1L)

#define RNG_UVA 0x80A00000UL

/* virtio-mmio register offsets (mirrors net driver + virtio_mmio.h). */
#define RNG_R_MAGIC 0x000u
#define RNG_R_VERSION 0x004u
#define RNG_R_DEVICE_ID 0x008u
#define RNG_R_FEAT 0x010u
#define RNG_R_FEAT_SEL 0x014u
#define RNG_R_DRV_FEAT 0x020u
#define RNG_R_DRV_SEL 0x024u
#define RNG_R_QSEL 0x030u
#define RNG_R_QMAX 0x034u
#define RNG_R_QNUM 0x038u
#define RNG_R_QREADY 0x044u
#define RNG_R_QNOTIFY 0x050u
#define RNG_R_ISTATUS 0x060u
#define RNG_R_IACK 0x064u
#define RNG_R_STATUS 0x070u
#define RNG_R_QDESC_LO 0x080u
#define RNG_R_QDRV_LO 0x090u
#define RNG_R_QDEV_LO 0x0a0u

/* DMA frame vpn (net precedent: high vpns 16/17, far from the <8-page
 * ELF image), mapped at the ABI's frame-window base (services/v2_uabi.h). */
#define RNG_DMA_VPN 16
#define RNG_DMA_VA ML_U_FRAME_VA(RNG_DMA_VPN)

/* Ring geometry is the KERNEL's (kernel/dma_window.h): desc[16] @0,
 * avail @256, used @512, ring metadata reserved below 1024; the 32B sample
 * buffer sits at 2048, above the reserved region. */
#define RNG_AVAIL_OFF 256u
#define RNG_USED_OFF 512u
#define RNG_BUF_OFF 2048u

/* Poll bound + ~2s deadline scaled from the DTB timebase (cached). */
#define RNG_POLL_BOUND 2000000
#define RNG_TIMEOUT_TICKS (2UL * u_tick_hz_cached())

/* Forward declarations: the RNG block above precedes the ecall helpers
 * (kept in net-driver order below); prototypes pin the linkage. */
static uint64_t u_rdtime(void);

static volatile uint32_t *rng_regs = 0;
static uint32_t rng_qnum = 0;
static uint16_t rng_seen = 0;
static uint64_t rng_last_t = 0;
/* Boot-seed cache (respawn support): the first RANDOM_REQ of this
 * boot generates the seed; later requests (a respawned cryptblk
 * re-running its boot handoff in the SAME boot) re-issue the same
 * words, so the volume keys derive identically and on-disk data
 * survives a cryptblk crash. Without this a blind cryptblk respawn
 * would silently rekey the volume. Lifetime = vault lifetime (the
 * vault already holds KEK slots + DRBG state for that long);
 * cryptblk-qube-gated like the generate path. Vault itself is
 * never respawned (supervise.h), so the cache cannot outlive the
 * boot it was issued in. */
static uint64_t seed_cache[V2_SEED_WORDS];
static int seed_cache_valid;

static void rng_fence(void)
{
    asm volatile("fence iorw,iorw" ::: "memory");
}

static uint32_t rng_r(volatile uint32_t *regs, uint32_t off)
{
    return *(volatile uint32_t *)((uintptr_t)regs + off);
}

static void rng_w(volatile uint32_t *regs, uint32_t off, uint32_t v)
{
    *(volatile uint32_t *)((uintptr_t)regs + off) = v;
}

/* Bind the virtio-rng transport (one-page identity check shape) and map one
 * PT_ALLOC'd DMA frame for queue 0 in the kernel's ring layout. Returns 1
 * live, 0 fail-closed (caller parks: no "RNG: up" without a live queue). */
static int vault_rng_bind(void)
{
    volatile uint32_t *regs = (volatile uint32_t *)RNG_UVA;
    long slot;
    volatile uint8_t *dma;
    unsigned long i;
    uint32_t qmax;
    /* The kernel maps exactly the discovered rng transport at RNG_UVA
     * (R1.2); confirm it. A kernel read-only zero page answers when no rng
     * transport was discovered, so this fails closed without faulting. */
    if (rng_r(regs, RNG_R_MAGIC) != VIRTIO_MAGIC_VAL)
        return 0;
    if (!rng_dev_match(rng_r(regs, RNG_R_DEVICE_ID)))
        return 0;
    /* The real queue length is min(V2_DMA_DESC_MAX, QUEUE_NUM_MAX): the kernel
     * programs exactly that on the first submit, so read the device cap here
     * (QUEUE_SEL resets to 0) and index the used ring with the same value.
     * QEMU's virtio-rng caps its queue at 8, below our 16 bound. */
    qmax = rng_r(regs, RNG_R_QMAX);
    rng_qnum = (qmax < 16u) ? qmax : 16u;
    if (rng_qnum == 0u)
        return 0;
    /* One DMA frame (RW only) for queue 0, in the KERNEL's ring layout
     * (kernel/dma_window.h): desc[16] @0, avail @256, used @512, the 32B
     * sample buffer @2048. The kernel performs the modern-transport bring-up
     * and programs the queue on the first V2_INV_DMA_SUBMIT, from its own
     * records: the leaf is READ-ONLY (dev_leaf_readonly_owner), so this
     * driver writes no device register. */
    slot = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    if (slot < 0 || u_invoke(V2_INV_MAP, slot, (long)RNG_DMA_VPN, 0) != 0)
        return 0;
    dma = (volatile uint8_t *)RNG_DMA_VA;
    for (i = 0; i < 4096UL; i++) /* bound: 4096 */
        dma[i] = 0;
    rng_fence();
    rng_regs = regs;
    rng_seen = 0;
    return 1;
}

/* Read 32B of device randomness through the bound queue 0. R1.4: we name the
 * sample buffer as one (vpn, off, len, dir=FROM_DEV) descriptor in OUR own
 * VSpace and call V2_INV_DMA_SUBMIT; the kernel validates ownership, writes
 * the descriptor chain + available entry, performs the one-time transport
 * bring-up on the first submit, and kicks. The driver names no address and
 * writes no queue register (the transport leaf is READ-ONLY). Completion is
 * polled on our own used ring (offset 512) with an rdtime deadline + u_yield
 * between polls, never a spin — the kernel raises IRQ notify bits only for
 * tids 6/9, so the vault polls. Returns 1 with hw full, 0 fail-closed (kernel
 * deny, short read, timeout, or no bind): the caller replies R_DENY and
 * wipes. */
static int vault_read_hw(uint8_t *hw)
{
    volatile uint8_t *used = (volatile uint8_t *)(RNG_DMA_VA + RNG_USED_OFF);
    volatile uint8_t *buf = (volatile uint8_t *)(RNG_DMA_VA + RNG_BUF_OFF);
    v2_dma_desc_t desc[1];
    uint64_t t0;
    int p;
    int done = 0;
    unsigned long i;
    uint32_t isr;
    if (!hw || rng_regs == 0)
        return 0;
    desc[0].vpn = (uint32_t)RNG_DMA_VPN;
    desc[0].off = RNG_BUF_OFF;
    desc[0].len = 32u;
    desc[0].dir = V2_DMA_DIR_FROM_DEV;
    rng_fence();
    if (u_invoke(V2_INV_DMA_SUBMIT, (long)desc, 1L, (long)RNG_DMA_VPN) != 0)
        return 0; /* kernel denied the submit: fail closed, no partial bytes */
    t0 = u_rdtime();
    for (p = 0; p < RNG_POLL_BOUND; p++)
    { /* bound: RNG_POLL_BOUND */
        if (*(volatile uint16_t *)(used + 2u) != rng_seen)
        {
            done = 1;
            break;
        }
        u_yield();
        if (u_rdtime() - t0 > (uint64_t)RNG_TIMEOUT_TICKS)
            break;
    }
    if (!done)
        return 0;
    /* Single-desc chain: the kernel publishes each one in the next descriptor
     * slot, so completion k names slot k % rng_qnum with the 32B device-write
     * length; anything else is a short/foreign read — fail closed, no partial
     * bytes out. The used ring is only rng_qnum entries long, so index it
     * modulo rng_qnum (the value the kernel programmed for QUEUE_NUM). */
    if (*(volatile uint32_t *)(used + 4u + (unsigned long)(rng_seen % (uint16_t)rng_qnum) * 8u) !=
        (uint32_t)(rng_seen % (uint16_t)rng_qnum))
        return 0;
    if (*(volatile uint32_t *)(used + 8u + (unsigned long)(rng_seen % (uint16_t)rng_qnum) * 8u) != 32u)
        return 0;
    rng_fence();
    for (i = 0u; i < 32u; i++) /* bound: 32 */
        hw[i] = buf[i];
    rng_seen = (uint16_t)(rng_seen + 1u);
    /* Interrupt ack: the store faults to the kernel (READ-ONLY leaf), which
     * re-reads INTERRUPT_STATUS, writes IACK, and skips the store
     * (dma_leaf_store_kick). */
    isr = rng_r(rng_regs, RNG_R_ISTATUS);
    if (isr)
        rng_w(rng_regs, RNG_R_IACK, isr);
    rng_fence();
    return 1;
}

static void u_putdigit(unsigned long v)
{
    u_putc((char)('0' + (v & 0xFUL)));
}

static uint64_t u_rdtime(void)
{
    uint64_t t;
    asm volatile("rdtime %0" : "=r"(t));
    return t;
}

#endif /* V2_MAIN_RNG_H */
