/*
 * caps_revoke.h - frame and capability revocation.
 *
 * Verbatim split from caps.h; included only by caps.h and compiled
 * in the same TU. Not standalone: depends on types and macros from
 * caps.h and earlier capability unity headers.
 */
#ifndef V2_CAPS_REVOKE_H
#define V2_CAPS_REVOKE_H

/* Kernel-authority core of REVOKE: destroy every non-root cap to frame f
 * and every mapping of f, system-wide, with no actor check. Used by the
 * actor-checked v2_revoke below and by kernel-driven teardown (qube
 * destroy, exec, failed ELF load), where the kernel is the authority.
 * bound: threads x (slots + vpn slots). */
static inline void v2_revoke_frame(v2_caps_t *st, unsigned long f)
{
    unsigned long u;
    int i;
    if (!st)
        return;
    for (u = 0; u < st->nthreads; u++)
    {
        for (i = 0; i < V2_CAP_SLOTS; i++)
        {
            v2_capslot_t *c = &st->caps[u][i];
            if (c->valid && c->obj == f && !c->root)
                c->valid = 0;
        }
        for (i = 0; i < V2_VPN_SLOTS; i++)
        {
            v2_mapslot_t *m = &st->vm[u][i];
            if (m->valid && m->frame == f)
                m->valid = 0;
        }
    }
}

/* REVOKE t slot: destroy every NON-ROOT cap to the object system-wide,
 * drop every mapping to it. Roots (the allocator's caps) survive so the
 * mem_server can re-issue. Mirrors d_revoke. */
static inline int v2_revoke(v2_caps_t *st, unsigned long t, unsigned long slot)
{
    if (!st || !v2_has_cap(st, t, slot))
        return V2_ERR_INVALID;
    v2_revoke_frame(st, st->caps[t][slot].obj);
    return V2_OK;
}

#endif /* V2_CAPS_REVOKE_H */
