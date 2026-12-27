/* kernel/irq.c - PLIC enable/disable + IRQ route table. No device logic.
 *
 * Teardown revocation (R1.3): a destroyed tid must keep no IRQ authority, so
 * this TU owns both the route table (irq_bind/irq_unbind/irq_lookup/
 * irq_release_tid) and the PLIC enable bits (irq_plic_enable/
 * irq_plic_disable). QDESTROY calls irq_release_tid(t) per dying tid; the
 * enable bits are also mirrored in a host-visible shadow so the host tests
 * drive the real bit math (there is ONE enable model, see irq_enable_shadow).
 *
 * Upstream refs:
 * - RISC-V Privileged Spec Ch.4 (sie: SSIE=bit1, STIE=bit5, SEIE=bit9).
 * - SiFive FU540-C000 PLIC + QEMU `virt` PLIC: priority array at
 *   PLIC_BASE+4*irq, enable array of 32-bit words (word=irq/32,
 *   bit=irq%32), threshold/claim-complete per hart context; source 0
 *   is reserved (claim 0 = "no IRQ").
 * - CHERI RISC-V ISA (purecap): MMIO must go through tagged capabilities
 *   with bounds/perms. Stock builds use integer-derived pointers via the
 *   helpers below; purecap must plumb platform-provided MMIO caps through
 *   those same helpers (single swap point, see irq_plic_reg).
 */
#include <stdint.h>

#include "irq.h"
#include "kinternal.h"
#include "platform.h"
#include "services.h"

/* Critical-section fence around route-table wake transitions. Interrupt
 * gating is RISC-V-only (blk_hal.h precedent): host unit tests compile
 * this TU for x86 (test_irq.c) and take the no-op fallback.
 * Trap entry already clears sstatus.SIE, so inside irq_trap() these only
 * mask STIE/SEIE bits (no M-mode effect); thread-context callers
 * (NOTIFY/WAIT analogues) rely on them for the state transition. */
#ifdef __riscv
static inline void irq_fence_off(void)
{
    asm volatile("csrc sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* STIE+SEIE */
}

static inline void irq_fence_on(void)
{
    asm volatile("csrs sie, %0" ::"r"(SIE_MASK_STIE_SEIE) : "memory"); /* STIE+SEIE */
}
#else
static inline void irq_fence_off(void)
{
}

static inline void irq_fence_on(void)
{
}
#endif

/* CHERI note: irq_routes[].bits is a plain badge mask (never a pointer).
 * uctx_t.regs[] is uint64_t, so capability tags would not survive a
 * context switch; purecap needs a tag-preserving save area (future work).
 * The handler only touches the route owner tid (no global TCB scan). */

static irq_route_t irq_routes[IRQ_ROUTES_MAX];

/* R1.3 host-visible PLIC enable shadow: the SINGLE enable model. irq_plic_enable
 * and irq_plic_disable both update it, and on the target the MMIO RMW writes
 * this word (not a fresh MMIO read), so the host tests observe exactly the
 * state the hardware gets — a second, drifting model cannot appear.
 * irq_enable_word/irq_enable_bit stay the single source for the bit position.
 * One 32-bit word per 32 PLIC sources; zeroed by irq_init (and by start.S). */
static uint32_t irq_enable_shadow[PLIC_MAX_IRQ / 32u];

/* Host-testable PLIC helpers (also used by the target MMIO path). */
int irq_is_valid_source(uint32_t irq)
{
    if (irq == 0 || irq == VIRTIO_IRQ_NOT_FOUND)
        return 0;
    if (irq >= PLIC_MAX_IRQ)
        return 0;
    return 1;
}

uint32_t irq_enable_word(uint32_t irq)
{
    return irq / 32u;
}

uint32_t irq_enable_bit(uint32_t irq)
{
    return 1u << (irq % 32u);
}

int irq_claim_matches(uint32_t claim, uint32_t dev_irq)
{
    if (claim == 0 || claim == VIRTIO_IRQ_NOT_FOUND)
        return 0;
    if (dev_irq == 0 || dev_irq == VIRTIO_IRQ_NOT_FOUND)
        return 0;
    return claim == dev_irq;
}

void irq_init(void)
{
    int i;
    for (i = 0; i < IRQ_ROUTES_MAX; i++)
    { /* bound: IRQ_ROUTES_MAX */
        irq_routes[i].irq = VIRTIO_IRQ_NOT_FOUND;
        irq_routes[i].tid = 0;
        irq_routes[i].kind = IRQ_KIND_NONE;
        irq_routes[i].bits = 0;
    }
    for (i = 0; i < (int)(PLIC_MAX_IRQ / 32u); i++)
    { /* bound: PLIC_MAX_IRQ/32 words (2) */
        irq_enable_shadow[i] = 0;
    }
}

int irq_bind(uint32_t irq, uint8_t tid, uint8_t kind, uint64_t bits)
{
    int i;
    int empty = -1;
    if (!irq_is_valid_source(irq))
        return -1;
    if (kind != IRQ_KIND_NET && kind != IRQ_KIND_BLK && kind != IRQ_KIND_INPUT && kind != IRQ_KIND_STUB)
        return -1;
    /* Mechanism-level binding: any live thread may own a route so teardown
     * and tests can model arbitrary owners. Production discovery goes
     * through irq_bind_service(), which derives the owner from the kind
     * and so cannot pair a device class with the wrong thread. */
    if (tid >= (uint8_t)NTHREADS)
        return -1;
    if (kind != IRQ_KIND_STUB && bits == 0)
        return -1;
    for (i = 0; i < IRQ_ROUTES_MAX; i++)
    { /* bound: IRQ_ROUTES_MAX */
        if (irq_routes[i].irq == irq)
        {
            irq_routes[i].tid = tid;
            irq_routes[i].kind = kind;
            irq_routes[i].bits = bits;
            return 0;
        }
        if (empty < 0 && irq_routes[i].irq == VIRTIO_IRQ_NOT_FOUND)
            empty = i;
    }
    if (empty < 0)
        return -1;
    irq_routes[empty].irq = irq;
    irq_routes[empty].tid = tid;
    irq_routes[empty].kind = kind;
    irq_routes[empty].bits = bits;
    return 0;
}

/* D4: production callers bind by device class, not by raw tid. The owner
 * is derived here, so a discovery path cannot route a NIC IRQ to the GUI
 * thread (or any other non-owner) even if it passes the wrong constant. */
int irq_bind_service(uint32_t irq, uint8_t kind, uint64_t bits)
{
    uint8_t tid;
    switch (kind)
    {
    case IRQ_KIND_NET:
        tid = (uint8_t)T_NET;
        break;
    case IRQ_KIND_BLK:
        tid = (uint8_t)T_CRYPTBLK;
        break;
    case IRQ_KIND_INPUT:
        tid = (uint8_t)T_GUI;
        break;
    case IRQ_KIND_STUB:
        tid = 0;
        break;
    default:
        return -1;
    }
    return irq_bind(irq, tid, kind, bits);
}

int irq_lookup(uint32_t irq, uint8_t *tid, uint8_t *kind, uint64_t *bits){
    int i;
    if (irq == 0 || irq == VIRTIO_IRQ_NOT_FOUND)
        return 0;
    for (i = 0; i < IRQ_ROUTES_MAX; i++)
    { /* bound: IRQ_ROUTES_MAX */
        if (irq_routes[i].irq == irq)
        {
            if (tid)
                *tid = irq_routes[i].tid;
            if (kind)
                *kind = irq_routes[i].kind;
            if (bits)
                *bits = irq_routes[i].bits;
            return 1;
        }
    }
    return 0;
}

/* R1.3: drop the route for `irq` only when its owner is `tid`. Fail closed
 * (non-zero, no change) on an invalid irq, an invalid tid, an empty slot, or a
 * route owned by a DIFFERENT tid (never steal another tid's route). */
int irq_unbind(uint32_t irq, int tid)
{
    int i;
    if (!irq_is_valid_source(irq))
        return -1;
    if (tid < 0 || tid >= NTHREADS)
        return -1;
    for (i = 0; i < IRQ_ROUTES_MAX; i++)
    { /* bound: IRQ_ROUTES_MAX */
        if (irq_routes[i].irq == irq)
        {
            if (irq_routes[i].tid != (uint8_t)tid)
                return -1; /* another tid's route: never steal it */
            irq_routes[i].irq = VIRTIO_IRQ_NOT_FOUND;
            irq_routes[i].tid = 0;
            irq_routes[i].kind = IRQ_KIND_NONE;
            irq_routes[i].bits = 0;
            return 0;
        }
    }
    return -1; /* empty slot: nothing bound */
}

/* R2 composition: one bounded scan of the route table that releases every
 * route a tid owns — irq_unbind (so irq_lookup can no longer wake it) plus
 * irq_plic_disable (so the line stops delivering). QDESTROY cannot scan the
 * private table itself, so the composition lives here with the primitives.
 * Returns the number of routes released (0 for an invalid tid / no routes). */
int irq_release_tid(int tid)
{
    int i;
    int n = 0;
    if (tid < 0 || tid >= NTHREADS)
        return 0;
    for (i = 0; i < IRQ_ROUTES_MAX; i++)
    { /* bound: IRQ_ROUTES_MAX */
        uint32_t irq = irq_routes[i].irq;
        if (irq == VIRTIO_IRQ_NOT_FOUND)
            continue;
        if (irq_routes[i].tid != (uint8_t)tid)
            continue;
        if (irq_unbind(irq, tid) == 0)
        {
            (void)irq_plic_disable(irq);
            n++;
        }
    }
    return n;
}

#ifdef __riscv
/* MMIO single swap point. Stock: integer-derived pointer (QEMU virt PLIC
 * is identity-mapped for S-mode). Purecap TODO: replace the casts below
 * with platform-provided __capability MMIO caps (tagged, bounded to the
 * PLIC window, RW, no X/CAP-store); integer-derived caps fault. */
static inline volatile uint32_t *irq_plic_reg(uintptr_t addr)
{
#ifdef __CHERI_PURE_CAPABILITY__
    /* Placeholder shape (mirrors userspace/drivers/plic.c purecap path):
     * derive from the platform MMIO cap once it exists. */
    __capability volatile uint32_t *cap = (__capability volatile uint32_t *)(void *)addr;
    return (volatile uint32_t *)cap;
#else
    return (volatile uint32_t *)addr;
#endif
}
#endif

#if defined(__riscv)
/* Write one enable word to hart-0 M context and EVERY hart's S context
 * (SMP step 3a), mirroring irq_plic_enable. The value is the R1.3
 * shadow, so hardware and the host-observable model share one source
 * and cannot diverge. Programming offline harts' contexts is harmless
 * MMIO (they pick the enables up when they come online). */
static void irq_plic_store_enable(uint32_t word, uint32_t val)
{
    unsigned long h;
    volatile uint32_t *en_m = irq_plic_reg(v2_plic_base_v + (uintptr_t)PLIC_OFF_ENABLE_M + (uintptr_t)word * 4u);
    *en_m = val;
    for (h = 0; h < (unsigned long)V2_SMP_MAX_HARTS; h++) /* bound: hart contexts */
    {
        volatile uint32_t *en_s = irq_plic_reg(v2_plic_base_v + (uintptr_t)PLIC_OFF_ENABLE_S +
                                               (uintptr_t)h * 2u * (uintptr_t)PLIC_CTX_ENABLE_STRIDE +
                                               (uintptr_t)word * 4u);
        *en_s = val;
    }
}
#endif

int irq_plic_is_enabled(uint32_t irq)
{
    if (!irq_is_valid_source(irq))
        return 0;
    return (irq_enable_shadow[irq_enable_word(irq)] & irq_enable_bit(irq)) != 0;
}

void irq_plic_enable(uint32_t irq)
{
    uint32_t w;
    uint32_t b;
    if (!irq_is_valid_source(irq))
        return;
    w = irq_enable_word(irq);
    b = irq_enable_bit(irq);
    irq_enable_shadow[w] |= b; /* single enable model (host-visible) */
#if defined(__riscv)
    {
        volatile uint32_t *prio;
        volatile uint32_t *th_m;
        /* Boot path (device_init, hart0) and QDESTROY trap path: the
         * shadow RMW is serialized by the BKL on trap paths. */
        prio = irq_plic_reg(v2_plic_base_v + (uintptr_t)4u * (uintptr_t)irq);
        th_m = irq_plic_reg(v2_plic_base_v + (uintptr_t)PLIC_OFF_THRESH_M);
        *prio = 1;
        irq_plic_store_enable(w, irq_enable_shadow[w]);
        *th_m = 0;
        {
            unsigned long h;
            for (h = 0; h < (unsigned long)V2_SMP_MAX_HARTS; h++) /* bound: hart contexts */
            {
                volatile uint32_t *th = irq_plic_reg(v2_plic_base_v + (uintptr_t)PLIC_OFF_THRESH_S +
                                                     (uintptr_t)h * 2u * (uintptr_t)PLIC_CTX_THRESH_STRIDE);
                *th = 0;
            }
        }
        asm volatile("fence iorw,iorw" ::: "memory"); /* order MMIO before SIE on */
    }
#endif
}

/* R1.3: clear irq's PLIC enable bit in both hart-0 contexts. Fail closed on an
 * invalid irq (returns -1, no state change); 0 on success. */
int irq_plic_disable(uint32_t irq)
{
    uint32_t w;
    uint32_t b;
    if (!irq_is_valid_source(irq))
        return -1;
    w = irq_enable_word(irq);
    b = irq_enable_bit(irq);
    irq_enable_shadow[w] &= ~b; /* single enable model (host-visible) */
#if defined(__riscv)
    irq_plic_store_enable(w, irq_enable_shadow[w]);
    asm volatile("fence iorw,iorw" ::: "memory");
#endif
    return 0;
}

#ifdef __riscv /* target-only: PLIC MMIO + thread table (host test covers the route table above) */
/* irq_wake_wait: make `tid` runnable if it is a genuine WAIT waiter and
 * hand it the pre-delivered notify bits as its WAIT return value. Pending
 * bits stay set, so a re-WAIT still collects them. Caller is in trap or
 * SIE-masked context (single-hart). Returns 1 if it woke the thread. */
static int irq_wake_wait(uint8_t tid)
{
    if (threads[tid].state != T_BLOCKED || threads[tid].wait_kind != V2_WK_WAIT)
        return 0;
    irq_fence_off();
    threads[tid].state = T_RUNNABLE;
    threads[tid].wait_kind = V2_WK_NONE;
    threads[tid].regs[10] = threads[tid].notify;
    irq_fence_on();
    return 1;
}

/* irq_trap: S-mode external IRQ via PLIC claim (S-mode external: virtio
 * IRQ via PLIC claim). Either context may carry the delivery (measured:
 * S does); net/blk/input are served independently so one trap can serve
 * several devices. Route-table driven: the owner tid + badge come from
 * irq_lookup, never from hardcoded thread indices. No device logic here
 * (kernel.h irq.c contract).
 *
 * SMP: claims are per-hart S-contexts (step 3a); route/notify state
 * is serialized by the BKL (handler entry acquires it). M-context
 * claim is hart0-only (only hart0's M context is programmed). */
void irq_trap(void)
{
    unsigned long hart = v2_this_hart()->hart;
    uint32_t s = *irq_plic_reg(v2_plic_base_v + (uintptr_t)PLIC_OFF_THRESH_S + 4u +
                               (uintptr_t)hart * 2u * (uintptr_t)PLIC_CTX_THRESH_STRIDE);
    uint32_t m = hart == 0 ? *irq_plic_reg(v2_plic_base_v + (uintptr_t)PLIC_OFF_THRESH_M + 4u) : 0u;
    uint32_t claims[2];
    int served_any = 0;
    uint8_t woken_tid = (uint8_t)NTHREADS; /* sentinel: not a valid tid */
    int i;
    claims[0] = s;
    claims[1] = m;
    for (i = 0; i < 2; i++)
    { /* bound: 2 PLIC contexts */
        uint32_t c = claims[i];
        uint8_t tid = 0;
        uint8_t kind = IRQ_KIND_NONE;
        uint64_t bits = 0;
        if (c == 0)
            continue; /* spurious/empty claim: never matches, never wakes */
        if (!irq_lookup(c, &tid, &kind, &bits))
            continue; /* unknown source: fail-closed, counted below */
        served_any = 1;
        if (kind == IRQ_KIND_STUB)
            continue; /* known, no owner yet: complete silently */
        if (!irq_kind_wakes(kind))
            continue;
        if (tid >= (uint8_t)NTHREADS)
            continue;
        threads[tid].notify |= bits;
        /* NOTIFY discipline: wake only genuine WAIT waiters. Uniform
         * wake-delivery for all kinds (sys_notify precedent): a thread
         * woken from WAIT resumes past the ecall with stale a0, so
         * pre-deliver pending bits as its WAIT return; pending stays
         * set, so a re-WAIT still collects. */
        if (irq_wake_wait(tid))
            woken_tid = tid;
        else if (tid == woken_tid)
        {
            /* Coalesce: second source for the same owner in one trap
             * (e.g. kbd+mouse -> tid 10) refreshes the pre-delivered
             * return so the first wake does not drop the second bit. */
            threads[tid].regs[10] = threads[tid].notify;
        }
    }
    if ((s != 0 || m != 0) && !served_any)
        kputs("IRQ: unexpected\n");
    if (s != 0)
        *irq_plic_reg(v2_plic_base_v + (uintptr_t)PLIC_OFF_THRESH_S + 4u +
                      (uintptr_t)hart * 2u * (uintptr_t)PLIC_CTX_THRESH_STRIDE) = s;
    if (m != 0)
        *irq_plic_reg(v2_plic_base_v + (uintptr_t)PLIC_OFF_THRESH_M + 4u) = m;
    /* Halt-context return guard: if this trap was taken from
     * halt (cur_ctx == &halt_ctx: idle wfi, S-origin), the
     * trap.S epilogue would restore the zeroed halt save area
     * (sepc=0, sp=0) and sret into a fault — then re-trap from
     * S-mode and corrupt the entry swap (burst-race signature).
     * Never return from a halt entry: schedule a woken thread,
     * or re-park (halt_no_runnable re-arms the halt protocol:
     * cur_ctx, sscratch, SIE, timer-max). This is the only
     * schedule-from-handler path (net/blk/input all ride it). */
    if (cur_ctx == &halt_ctx)
    {
        int n = pick_next();
        if (n >= 0)
            enter_thread(n);
        halt_no_runnable();
    }
    return;
}

/* irq_deliver_kind: post a route's completion badge WITHOUT a PLIC claim.
 *
 * dma_leaf_store_kick() honours an owner's INTERRUPT_ACK store by clearing the
 * device line. The PLIC is level-triggered, so if the owner acks after it saw
 * the used-ring advance but before this hart claims the line, the claim reads
 * 0 ("no IRQ") and irq_trap() never posts the badge. The owner then blocks in
 * V2_WAIT forever even though the request completed — the intermittent
 * "CRYPT: reseed" stall. The ack is proof the owner observed completion, so
 * post the same badge here; OR-ing it with a real delivery is idempotent. */
void irq_deliver_kind(uint8_t tid, uint8_t kind)
{
    int i;
    if (tid >= (uint8_t)NTHREADS || !irq_kind_wakes(kind))
        return;
    for (i = 0; i < IRQ_ROUTES_MAX; i++)
    { /* bound: IRQ_ROUTES_MAX */
        if (irq_routes[i].irq == VIRTIO_IRQ_NOT_FOUND)
            continue;
        if (irq_routes[i].tid != tid || irq_routes[i].kind != kind)
            continue;
        threads[tid].notify |= irq_routes[i].bits;
        (void)irq_wake_wait(tid);
    }
}

#endif /* __riscv: irq_trap */
