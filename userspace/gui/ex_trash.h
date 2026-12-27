/*
 * ex_trash.h - delete, restore, purge and empty-bin operations.
 *
 * Verbatim split from explorer.h; included only by that header. Not
 * standalone: shares the node model and geometry defined in earlier
 * unity headers.
 */
#ifndef EX_TRASH_H
#define EX_TRASH_H

/* ---- Trash ------------------------------------------------------------- */

/* Only files and folders can be deleted: the root would leave the explorer
 * nowhere to stand. The toolbar reads this to grey Delete out, so the button
 * and the model can never disagree about what is deletable. */
static inline int ex_deletable(uint32_t id)
{
    return ex_id_ok(id) && ex_kind(id) != (uint8_t)EX_KIND_ROOT;
}

/* Put a node in the bin. A node already in the bin is a no-op rather than a
 * duplicate. Returns 1 when it moved. */
static inline int ex_delete(ex_state_t *st, uint32_t id)
{
    if (!ex_id_ok(id) || st->trash_n >= (uint8_t)EX_NODES)
        return 0;
    if (!ex_deletable(id))
        return 0;
    if (st->deleted[id])
        return 0;
    st->deleted[id] = 1u;
    st->trash[st->trash_n++] = (uint8_t)id;
    return 1;
}

static inline uint32_t ex_trash_count(const ex_state_t *st)
{
    return st->trash_n;
}

/* Node in bin slot i, or EX_NONE. Slots are append-only until a restore or a
 * sweep closes the gap, so i is a stable handle for one paint pass. */
static inline uint32_t ex_trash_at(const ex_state_t *st, uint32_t i)
{
    return i < (uint32_t)st->trash_n ? (uint32_t)st->trash[i] : (uint32_t)EX_NONE;
}

/* Restore bin slot i: the node becomes live again (with its children).
 * Returns the restored node id, or EX_NONE. */
static inline uint32_t ex_restore(ex_state_t *st, uint32_t i)
{
    uint32_t id, k;
    if (i >= (uint32_t)st->trash_n)
        return (uint32_t)EX_NONE;
    id = (uint32_t)st->trash[i];
    st->deleted[id] = 0u;
    for (k = i; k + 1u < (uint32_t)st->trash_n; k++) /* bound: EX_NODES */
        st->trash[k] = st->trash[k + 1u];
    st->trash_n--;
    return id;
}

static inline void ex_empty_trash(ex_state_t *st)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)st->trash_n; i++) /* bound: EX_NODES */
        st->deleted[st->trash[i]] = 2u;         /* purged: never restorable */
    st->trash_n = 0u;
}

/* A purged node stays hidden forever; ex_delete() must not resurrect it. */
static inline int ex_purged(const ex_state_t *st, uint32_t id)
{
    return ex_id_ok(id) && st->deleted[id] == 2u;
}

#endif /* EX_TRASH_H */
