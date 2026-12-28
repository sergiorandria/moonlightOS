/*
 * caps_map.h - mapping, unmap and PTE rights helpers.
 *
 * Verbatim split from caps.h; included only by caps.h and compiled
 * in the same TU. Not standalone: depends on types and macros from
 * caps.h and earlier capability unity headers.
 */
#ifndef V2_CAPS_MAP_H
#define V2_CAPS_MAP_H

/* MAP t slot vpn: map the frame through a valid cap. Mapping rights = cap
 * rights (X allowed for ELF code, W^X enforced). Mirrors d_map. */
static inline int v2_map(v2_caps_t *st, unsigned long t, unsigned long slot, unsigned long vpn)
{
    const v2_capslot_t *c;
    int i;
    if (!st || !v2_has_cap(st, t, slot))
        return V2_ERR_INVALID;
    if (v2_vm_find(st, t, vpn) >= 0)
        return V2_ERR_INVALID;
    c = &st->caps[t][slot];
    if (c->rights & V2_RIGHT_QX)
        return V2_ERR_INVALID; /* QX is an IPC-gate bit, never a memory right */
    if ((c->rights & V2_RIGHT_W) && (c->rights & V2_RIGHT_X))
        return V2_ERR_INVALID; /* W^X: mapping cannot be both writable and executable */
    for (i = 0; i < V2_VPN_SLOTS; i++)
    {
        if (!st->vm[t][i].valid)
        {
            st->vm[t][i].valid = 1;
            st->vm[t][i].vpn = vpn;
            st->vm[t][i].frame = c->obj;
            st->vm[t][i].rights = c->rights;
            return V2_OK;
        }
    }
    return V2_ERR_OVERFLOW;
}

/* UNMAP t vpn: drop one mapping. Mirrors d_unmap (absent mapping is an
 * error, fail-closed). */
static inline int v2_unmap(v2_caps_t *st, unsigned long t, unsigned long vpn)
{
    int i = v2_vm_find(st, t, vpn);
    if (!st || i < 0)
        return V2_ERR_INVALID;
    st->vm[t][i].valid = 0;
    return V2_OK;
}

/* Compute Sv39 PTE flags from mapping rights (W^X enforced by model).
 * Returns flags suitable for PTE: U|A|D|R|W|X as appropriate.
 * W^X is enforced: if both W and X are set, X is dropped (should not happen if model is correct). */
static inline unsigned long v2_vm_install_rights(unsigned long rights)
{
    unsigned long flags = 0;
    rights &= 0x7UL; /* mask: QX never reaches hardware flags */
    if (rights & V2_RIGHT_R)
        flags |= 1UL << 1; /* PTE_R */
    if (rights & V2_RIGHT_W)
        flags |= (1UL << 2) | (1UL << 3); /* PTE_W | PTE_D */
    if ((rights & V2_RIGHT_X) && !(rights & V2_RIGHT_W))
        flags |= 1UL << 4;            /* PTE_X (only if not W) */
    flags |= (1UL << 0) | (1UL << 6); /* PTE_V | PTE_A (valid + accessed) */
    return flags;
}

#endif /* V2_CAPS_MAP_H */
