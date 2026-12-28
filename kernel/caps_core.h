/*
 * caps_core.h - capability validity, lookup and state init.
 *
 * Verbatim split from caps.h; included only by caps.h and compiled
 * in the same TU. Not standalone: depends on types and macros from
 * caps.h and earlier capability unity headers.
 */
#ifndef V2_CAPS_CORE_H
#define V2_CAPS_CORE_H

static inline int v2_cap_ok(unsigned long obj, unsigned long rights)
{
    if (rights & ~(V2_RIGHT_R | V2_RIGHT_W | V2_RIGHT_X | V2_RIGHT_QX))
        return 0;
    if ((rights & V2_RIGHT_W) && (rights & V2_RIGHT_X))
        return 0; /* W^X: never both write and execute */
    if (obj >= (unsigned long)V2_FRAMES_MAX)
    {
        /* Only a QX-only cap may carry the no-frame sentinel; every other
         * out-of-range obj is not a capability (the frame-id path). */
        return (rights & (V2_RIGHT_R | V2_RIGHT_W | V2_RIGHT_X)) == 0 && (rights & V2_RIGHT_QX) != 0 ? 1 : 0;
    }
    return 1;
}

static inline int v2_cap_holder_ok(const v2_caps_t *st, unsigned long t)
{
    return st && t < st->nthreads && st->nthreads <= (unsigned long)V2_CAP_THREADS;
}

static inline int v2_has_cap(const v2_caps_t *st, unsigned long t, unsigned long s)
{
    const v2_capslot_t *c;
    if (!v2_cap_holder_ok(st, t))
        return 0;
    if (s >= (unsigned long)V2_CAP_SLOTS)
        return 0;
    c = &st->caps[t][s];
    return c->valid && v2_cap_ok(c->obj, c->rights);
}

/* Find a mapping for (t, vpn). Returns index or -1. bound: V2_VPN_SLOTS. */
static inline int v2_vm_find(const v2_caps_t *st, unsigned long t, unsigned long vpn)
{
    int i;
    if (!v2_cap_holder_ok(st, t))
        return -1;
    for (i = 0; i < V2_VPN_SLOTS; i++)
        if (st->vm[t][i].valid && st->vm[t][i].vpn == vpn)
            return i;
    return -1;
}

/* Init: thread 0 gets root caps on every frame (the mem_server); every
 * other table is empty; data is zero; no mappings. Mirrors init_dstate. */
static inline void v2_caps_init(v2_caps_t *st, unsigned long nthreads)
{
    unsigned long t;
    int i;
    if (!st)
        return;
    if (nthreads < 1)
        nthreads = 1;
    if (nthreads > (unsigned long)V2_CAP_THREADS)
        nthreads = (unsigned long)V2_CAP_THREADS;
    st->nthreads = nthreads;
    for (t = 0; t < (unsigned long)V2_CAP_THREADS; t++)
    {
        for (i = 0; i < V2_CAP_SLOTS; i++)
        {
            st->caps[t][i].valid = 0;
            st->caps[t][i].obj = 0;
            st->caps[t][i].rights = 0;
            st->caps[t][i].root = 0;
        }
        for (i = 0; i < V2_VPN_SLOTS; i++)
        {
            st->vm[t][i].valid = 0;
            st->vm[t][i].vpn = 0;
            st->vm[t][i].frame = 0;
            st->vm[t][i].rights = 0;
        }
    }
    for (i = 0; i < V2_FRAMES_MAX; i++) /* bound: V2_FRAMES_MAX */
        st->fdata[i] = 0;
    for (i = 0; i < V2_FRAMES_MAX && i < V2_CAP_SLOTS; i++)
    { /* bound: min(FRAMES_MAX, CAP_SLOTS) */
        /* Init roots: thread 0 holds a root cap on every frame the table
         * can name (the first V2_CAP_SLOTS frames). */
        st->caps[0][i].valid = 1;
        st->caps[0][i].obj = (unsigned long)i;
        st->caps[0][i].rights = V2_RIGHT_RW;
        st->caps[0][i].root = 1;
    }
}

#endif /* V2_CAPS_CORE_H */
