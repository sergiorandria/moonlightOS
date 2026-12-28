/*
 * caps_data.h - capability witness search and data path.
 *
 * Verbatim split from caps.h; included only by caps.h and compiled
 * in the same TU. Not standalone: depends on types and macros from
 * caps.h and earlier capability unity headers.
 */
#ifndef V2_CAPS_DATA_H
#define V2_CAPS_DATA_H

/* Slot holding a W-cap to frame f in t's table? (mirrors the d_write/d_read
 * existential; witness is found by bounded scan). */
static inline int v2_find_wcap(const v2_caps_t *st, unsigned long t, unsigned long f)
{
    int i;
    if (!v2_cap_holder_ok(st, t))
        return 0;
    for (i = 0; i < V2_CAP_SLOTS; i++)
    {
        const v2_capslot_t *c = &st->caps[t][i];
        if (c->valid && (c->rights & V2_RIGHT_W) && c->obj == f && v2_cap_ok(c->obj, c->rights))
            return 1;
    }
    return 0;
}

static inline int v2_find_rcap(const v2_caps_t *st, unsigned long t, unsigned long f)
{
    int i;
    if (!v2_cap_holder_ok(st, t))
        return 0;
    for (i = 0; i < V2_CAP_SLOTS; i++)
    {
        const v2_capslot_t *c = &st->caps[t][i];
        if (c->valid && (c->rights & V2_RIGHT_R) && c->obj == f && v2_cap_ok(c->obj, c->rights))
            return 1;
    }
    return 0;
}

/* Data path: needs cap right AND mapping right. Mirrors d_write/d_read. */
static inline int v2_write(v2_caps_t *st, unsigned long t, unsigned long vpn, uint64_t val)
{
    int i;
    unsigned long f;
    if (!st)
        return V2_ERR_INVALID;
    i = v2_vm_find(st, t, vpn);
    if (i < 0)
        return V2_ERR_INVALID;
    if (!(st->vm[t][i].rights & V2_RIGHT_W))
        return V2_ERR_INVALID;
    f = st->vm[t][i].frame;
    if (f >= (unsigned long)V2_FRAMES_MAX)
        return V2_ERR_INVALID;
    if (!v2_find_wcap(st, t, f))
        return V2_ERR_INVALID;
    st->fdata[f] = val;
    return V2_OK;
}

static inline int v2_read(v2_caps_t *st, unsigned long t, unsigned long vpn, uint64_t *out)
{
    int i;
    unsigned long f;
    if (!st || !out)
        return V2_ERR_INVALID;
    *out = 0;
    i = v2_vm_find(st, t, vpn);
    if (i < 0)
        return V2_ERR_INVALID;
    if (!(st->vm[t][i].rights & V2_RIGHT_R))
        return V2_ERR_INVALID;
    f = st->vm[t][i].frame;
    if (f >= (unsigned long)V2_FRAMES_MAX)
        return V2_ERR_INVALID;
    if (!v2_find_rcap(st, t, f))
        return V2_ERR_INVALID;
    *out = st->fdata[f];
    return V2_OK;
}

/* W^X over mappings (mirrors noexec_vm): no mapping may carry both W and X.
 * QX is ignored here (never set on mappings: v2_map rejects it). */
static inline int v2_vm_noexec(const v2_caps_t *st)
{
    unsigned long t;
    int i;
    if (!st)
        return 0;
    for (t = 0; t < st->nthreads; t++)
    {
        for (i = 0; i < V2_VPN_SLOTS; i++)
        {
            if (st->vm[t][i].valid && (st->vm[t][i].rights & V2_RIGHT_W) && (st->vm[t][i].rights & V2_RIGHT_X))
                return 0;
        }
    }
    return 1;
}

#endif /* V2_CAPS_DATA_H */
