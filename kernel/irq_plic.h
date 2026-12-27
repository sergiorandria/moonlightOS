/*
 * irq_plic.h - PLIC MMIO access and enable/disable state transitions.
 *
 * Verbatim split from irq.c; included only by irq.c (and host tests
 * that include irq.c directly). Not standalone: shares the route
 * table, PLIC shadow and helpers defined in the earlier unity headers.
 */
#ifndef IRQ_PLIC_H
#define IRQ_PLIC_H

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

#endif /* IRQ_PLIC_H */
