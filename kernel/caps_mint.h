/*
 * caps_mint.h - capability mint and grant operations.
 *
 * Verbatim split from caps.h; included only by caps.h and compiled
 * in the same TU. Not standalone: depends on types and macros from
 * caps.h and earlier capability unity headers.
 */
#ifndef V2_CAPS_MINT_H
#define V2_CAPS_MINT_H

/* MINT t src rights dst: attenuate own cap into an empty slot of the same
 * table. Copies never inherit the root bit. Mirrors d_mint.
 * Rights may include X (for ELF code caps) or QX (IPC cross-qube grant);
 * W^X is enforced: no W+X together. QX attenuates via the subset check. */
static inline int v2_mint(v2_caps_t *st, unsigned long t, unsigned long src, unsigned long rights, unsigned long dst)
{
    const v2_capslot_t *c;
    if (!st || !v2_has_cap(st, t, src))
        return V2_ERR_INVALID;
    c = &st->caps[t][src];
    if ((rights & ~c->rights) != 0)
        return V2_ERR_INVALID;
    if (rights & ~(V2_RIGHT_R | V2_RIGHT_W | V2_RIGHT_X | V2_RIGHT_QX))
        return V2_ERR_INVALID;
    if ((rights & V2_RIGHT_W) && (rights & V2_RIGHT_X))
        return V2_ERR_INVALID; /* W^X: no write+execute together */
    if (dst >= (unsigned long)V2_CAP_SLOTS)
        return V2_ERR_INVALID;
    if (st->caps[t][dst].valid)
        return V2_ERR_INVALID;
    st->caps[t][dst].valid = 1;
    st->caps[t][dst].obj = c->obj;
    st->caps[t][dst].rights = rights;
    st->caps[t][dst].root = 0;
    return V2_OK;
}

/* GRANT from slot to dst_slot: copy a valid cap cross-thread (same rights,
 * root bit cleared; QX flows through verbatim so a holder can delegate the
 * cross-qube grant — attenuation happens at MINT time). The only op that
 * grows another thread. Mirrors d_grant. */
static inline int v2_grant(v2_caps_t *st, unsigned long from, unsigned long slot, unsigned long to, unsigned long dst)
{
    const v2_capslot_t *c;
    if (!st || !v2_has_cap(st, from, slot))
        return V2_ERR_INVALID;
    if (!v2_cap_holder_ok(st, to))
        return V2_ERR_INVALID;
    if (dst >= (unsigned long)V2_CAP_SLOTS)
        return V2_ERR_INVALID;
    if (st->caps[to][dst].valid)
        return V2_ERR_INVALID;
    c = &st->caps[from][slot];
    st->caps[to][dst].valid = 1;
    st->caps[to][dst].obj = c->obj;
    st->caps[to][dst].rights = c->rights;
    st->caps[to][dst].root = 0;
    return V2_OK;
}

/* GRANT with a kernel-chosen destination slot (V2_GRANT_ANY): the first free
 * slot in `to`'s table, returned as the slot index. Pinned destination slots
 * are only free while the receiver's image stays small - every ELF page takes
 * a cap slot from 0 upward, so a constant like slot 8 silently became a code
 * page once the service grew (the `wget` payload grant failed exactly that
 * way). A sender that cannot see the receiver's table must use this.
 * Returns the slot (>= 0) or V2_ERR_*. */
static inline int v2_grant_any(v2_caps_t *st, unsigned long from, unsigned long slot, unsigned long to)
{
    const v2_capslot_t *c;
    int i;
    if (!st || !v2_has_cap(st, from, slot))
        return V2_ERR_INVALID;
    if (!v2_cap_holder_ok(st, to))
        return V2_ERR_INVALID;
    c = &st->caps[from][slot];
    for (i = 0; i < V2_CAP_SLOTS; i++)
    { /* bound: V2_CAP_SLOTS */
        if (!st->caps[to][i].valid)
        {
            st->caps[to][i].valid = 1;
            st->caps[to][i].obj = c->obj;
            st->caps[to][i].rights = c->rights;
            st->caps[to][i].root = 0;
            return i;
        }
    }
    return V2_ERR_OVERFLOW;
}

#endif /* V2_CAPS_MINT_H */
