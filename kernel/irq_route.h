/*
 * irq_route.h - route init, bind, service binding, lookup, unbind and release.
 *
 * Verbatim split from irq.c; included only by irq.c (and host tests
 * that include irq.c directly). Not standalone: shares the route
 * table, PLIC shadow and helpers defined in the earlier unity headers.
 */
#ifndef IRQ_ROUTE_H
#define IRQ_ROUTE_H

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

#endif /* IRQ_ROUTE_H */
