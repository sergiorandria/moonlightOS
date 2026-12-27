/*
 * irq_state.h - interrupt fences, route table, PLIC shadow and source helpers.
 *
 * Verbatim split from irq.c; included only by irq.c (and host tests
 * that include irq.c directly). Not standalone: shares the route
 * table, PLIC shadow and helpers defined in the earlier unity headers.
 */
#ifndef IRQ_STATE_H
#define IRQ_STATE_H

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

#endif /* IRQ_STATE_H */
