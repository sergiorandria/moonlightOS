/*
 * irq_trap.h - target trap claim, waiter wake and completion badge delivery.
 *
 * Verbatim split from irq.c; included only by irq.c (and host tests
 * that include irq.c directly). Not standalone: shares the route
 * table, PLIC shadow and helpers defined in the earlier unity headers.
 */
#ifndef IRQ_TRAP_H
#define IRQ_TRAP_H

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

#endif /* IRQ_TRAP_H */
