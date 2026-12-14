/* tests/test_irq.c - host test of kernel/irq.c (no PLIC). */
#include "../kernel/irq.c"
#include <stdio.h>

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

int main(void)
{
    uint8_t tid = 99, kind = 99;
    uint64_t bits = 0;
    irq_init();
    /* R2.6: the IPC backpressure badge must not alias any device route,
     * scheduler wake or reserved stub badge (ipc.h arrives via
     * kinternal.h). sys_notify masks it, so a user bit cannot forge it. */
    CHECK((V2_NOTIFY_FLOW & (NET_IRQ_BIT | BLK_IRQ_BIT | KBD_IRQ_BIT |
                             MOUSE_IRQ_BIT | SERIAL_IRQ_BIT |
                             CLOCK_WAKE_BIT | NET_TICK_BIT |
                             RNG_IRQ_BIT_RESERVED | USB_IRQ_BIT_RESERVED |
                             GPU_IRQ_BIT_RESERVED | SOUND_IRQ_BIT_RESERVED)) == 0);
    CHECK(!irq_lookup(1, &tid, &kind, &bits));
    CHECK(irq_bind(VIRTIO_IRQ_NOT_FOUND, 6, IRQ_KIND_NET, NET_IRQ_BIT) < 0);
    CHECK(irq_bind(1, 6, 99, NET_IRQ_BIT) < 0);
    /* D4: wake routes need a badge and a live owner; production binds by
     * device class so the owner cannot be paired with the wrong thread. */
    CHECK(irq_bind(3, T_NET, IRQ_KIND_NET, 0) < 0);
    CHECK(irq_bind(4, (uint8_t)NTHREADS, IRQ_KIND_NET, NET_IRQ_BIT) < 0);
    CHECK(irq_bind_service(1, IRQ_KIND_NET, NET_IRQ_BIT) == 0);
    CHECK(irq_lookup(1, &tid, &kind, &bits));
    CHECK(tid == T_NET && kind == IRQ_KIND_NET && bits == NET_IRQ_BIT);
    CHECK(irq_bind_service(2, IRQ_KIND_BLK, BLK_IRQ_BIT) == 0);
    CHECK(irq_lookup(2, &tid, &kind, &bits));
    CHECK(tid == T_CRYPTBLK && kind == IRQ_KIND_BLK && bits == BLK_IRQ_BIT);
    CHECK(irq_bind_service(4, IRQ_KIND_INPUT, KBD_IRQ_BIT) == 0);
    CHECK(irq_lookup(4, &tid, &kind, &bits));
    CHECK(tid == T_GUI && kind == IRQ_KIND_INPUT && bits == KBD_IRQ_BIT);
    CHECK(irq_bind_service(5, 99, KBD_IRQ_BIT) < 0);
    CHECK(irq_bind(1, 99, IRQ_KIND_NET, NET_IRQ_BIT) < 0);
    CHECK(irq_bind(1, T_NET, IRQ_KIND_NET, NET_IRQ_BIT) == 0);
    CHECK(irq_lookup(1, &tid, &kind, &bits));
    CHECK(tid == T_NET && kind == IRQ_KIND_NET && bits == NET_IRQ_BIT);
    CHECK(irq_kind_wakes(kind));
    CHECK(irq_bind(2, 0, IRQ_KIND_STUB, GPU_IRQ_BIT_RESERVED) == 0);
    CHECK(irq_lookup(2, &tid, &kind, &bits));
    CHECK(kind == IRQ_KIND_STUB);
    CHECK(!irq_kind_wakes(kind));
    CHECK(irq_bind(1, T_NET, IRQ_KIND_NET, NET_IRQ_BIT) == 0); /* update */
    irq_plic_enable(1);

    /* RISC-V correctness (host vectors for target bit math):
     * - PLIC source 0 is reserved (SiFive PLIC spec, QEMU virt).
     * - SIE mask is STIE(bit5)+SEIE(bit9) (RISC-V Priv Spec Ch.4). */
    CHECK(irq_bind(0, T_NET, IRQ_KIND_NET, NET_IRQ_BIT) < 0); /* PLIC 0 reserved */
    CHECK(!irq_lookup(0, &tid, &kind, &bits));
    CHECK(!irq_is_valid_source(0));
    CHECK(!irq_is_valid_source(VIRTIO_IRQ_NOT_FOUND));
    CHECK(irq_is_valid_source(1));
    CHECK(!irq_is_valid_source(PLIC_MAX_IRQ));
    CHECK(irq_bind(PLIC_MAX_IRQ, T_NET, IRQ_KIND_NET, NET_IRQ_BIT) < 0);
    CHECK(irq_bind(PLIC_MAX_IRQ + 100u, T_NET, IRQ_KIND_NET, NET_IRQ_BIT) < 0);

    /* PLIC enable word/bit math (SiFive PLIC: enable array of 32-bit words). */
    CHECK(irq_enable_word(1) == 0u);
    CHECK(irq_enable_bit(1) == (1u << 1));
    CHECK(irq_enable_word(31) == 0u);
    CHECK(irq_enable_bit(31) == (1u << 31));
    CHECK(irq_enable_word(32) == 1u);
    CHECK(irq_enable_bit(32) == (1u << 0));
    CHECK(irq_enable_word(33) == 1u);
    CHECK(irq_enable_bit(33) == (1u << 1));

    /* Spurious-claim guard: PLIC claim 0 means "no IRQ" and must never
     * match a device, even if a device global were ever 0. */
    CHECK(!irq_claim_matches(0, 1));
    CHECK(!irq_claim_matches(1, 0));
    CHECK(!irq_claim_matches(0, 0));
    CHECK(!irq_claim_matches(1, VIRTIO_IRQ_NOT_FOUND));
    CHECK(irq_claim_matches(5, 5));
    CHECK(!irq_claim_matches(5, 6));

    /* SIE fence mask: STIE (bit 5) + SEIE (bit 9), not bits 4+5. */
    CHECK(SIE_MASK_STIE == (1UL << 5));
    CHECK(SIE_MASK_SEIE == (1UL << 9));
    CHECK(SIE_MASK_STIE_SEIE == ((1UL << 5) | (1UL << 9)));

    /* R1.3 teardown revocation: unbind a route and clear its PLIC enable.
     * The R1 host-visible enable shadow is the SAME state the target MMIO
     * path writes (kernel/irq.c), so these vectors drive the real code path,
     * never a parallel model. */
    irq_init();
    CHECK(!irq_plic_is_enabled(1)); /* nothing enabled after irq_init */
    irq_plic_enable(1);
    CHECK(irq_plic_is_enabled(1));
    /* Source 32 lives in the second enable word: irq_enable_word/bit stay the
     * single source for the shadow position, and the words track independently. */
    irq_plic_enable(32);
    CHECK(irq_plic_is_enabled(32));
    CHECK(!irq_plic_is_enabled(33));
    CHECK(irq_plic_disable(32) == 0);
    CHECK(!irq_plic_is_enabled(32));
    CHECK(irq_plic_is_enabled(1)); /* disable is per-source, not per-word */
    CHECK(irq_plic_disable(1) == 0);
    CHECK(!irq_plic_is_enabled(1));
    /* Fail closed on an invalid source: non-zero return, no state change. */
    CHECK(irq_plic_disable(0) != 0);
    CHECK(irq_plic_disable(VIRTIO_IRQ_NOT_FOUND) != 0);
    CHECK(irq_plic_disable(PLIC_MAX_IRQ) != 0);
    CHECK(!irq_plic_is_enabled(0));
    CHECK(!irq_plic_is_enabled(VIRTIO_IRQ_NOT_FOUND));
    CHECK(!irq_plic_is_enabled(PLIC_MAX_IRQ));

    /* irq_unbind: fail closed on an empty slot, an invalid irq/tid, or a route
     * owned by a DIFFERENT tid (never steal another tid's route); on success
     * the slot returns to empty. */
    irq_init();
    CHECK(irq_unbind(1, T_NET) != 0); /* empty slot -> failure */
    CHECK(irq_bind(1, T_NET, IRQ_KIND_NET, NET_IRQ_BIT) == 0);
    CHECK(irq_unbind(1, T_GUI) != 0); /* owned by another tid -> no steal */
    CHECK(irq_lookup(1, &tid, &kind, &bits)); /* route intact */
    CHECK(tid == T_NET && kind == IRQ_KIND_NET && bits == NET_IRQ_BIT);
    CHECK(irq_unbind(1, T_NET) == 0);
    CHECK(!irq_lookup(1, &tid, &kind, &bits)); /* slot empty again */
    CHECK(irq_unbind(1, T_NET) != 0);          /* already empty */
    CHECK(irq_unbind(PLIC_MAX_IRQ, T_NET) != 0);
    CHECK(irq_unbind(VIRTIO_IRQ_NOT_FOUND, T_NET) != 0);
    CHECK(irq_unbind(1, -1) != 0);
    CHECK(irq_unbind(1, NTHREADS) != 0);

    /* irq_release_tid (R2 composition): release every route a tid owns and
     * disable each line; another owner's route and line stay untouched. */
    irq_init();
    CHECK(irq_bind(1, T_GUI, IRQ_KIND_INPUT, KBD_IRQ_BIT) == 0);
    CHECK(irq_bind(2, T_GUI, IRQ_KIND_INPUT, MOUSE_IRQ_BIT) == 0);
    CHECK(irq_bind(3, T_NET, IRQ_KIND_NET, NET_IRQ_BIT) == 0);
    irq_plic_enable(1);
    irq_plic_enable(2);
    irq_plic_enable(3);
    CHECK(irq_release_tid(T_GUI) == 2); /* kbd + mouse: both of tid 10's routes */
    CHECK(!irq_lookup(1, &tid, &kind, &bits));
    CHECK(!irq_lookup(2, &tid, &kind, &bits));
    CHECK(!irq_plic_is_enabled(1));
    CHECK(!irq_plic_is_enabled(2));
    CHECK(irq_lookup(3, &tid, &kind, &bits)); /* other owner intact */
    CHECK(tid == T_NET);
    CHECK(irq_plic_is_enabled(3));      /* other line intact */
    CHECK(irq_release_tid(T_GUI) == 0); /* nothing left to release */
    CHECK(irq_release_tid(-1) == 0);
    CHECK(irq_release_tid(NTHREADS) == 0);

    puts("PASS: test_irq");
    return 0;
}
