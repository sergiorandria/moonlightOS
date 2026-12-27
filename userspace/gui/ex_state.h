/*
 * ex_state.h - working state, model queries, path and history.
 *
 * Verbatim split from explorer.h; included only by that header. Not
 * standalone: shares the node model and geometry defined in earlier
 * unity headers.
 */
#ifndef EX_STATE_H
#define EX_STATE_H

/* Working state: one delete bit per node plus a LIFO of deleted nodes.
 * A node is listed by its folder only while its bit is clear. */
typedef struct
{
    uint8_t deleted[EX_NODES];
    uint8_t trash[EX_NODES];
    uint8_t trash_n;
    uint8_t folder; /* the directory File System is showing */
    uint8_t hist[EX_NODES]; /* Back stack: previous folders, most recent last */
    uint8_t hist_n;
} ex_state_t;

static inline void ex_init(ex_state_t *st)
{
    uint32_t i;
    for (i = 0; i < (uint32_t)EX_NODES; i++) /* bound: EX_NODES */
    {
        st->deleted[i] = 0u;
        st->trash[i] = 0u;
    }
    st->trash_n = 0u;
    st->folder = 0u;
    st->hist_n = 0u;
}

static inline int ex_id_ok(uint32_t id)
{
    return id < (uint32_t)EX_NODES;
}

static inline const char *ex_name(uint32_t id)
{
    return ex_id_ok(id) ? ex_nodes[id].name : "";
}

static inline uint8_t ex_kind(uint32_t id)
{
    return ex_id_ok(id) ? ex_nodes[id].kind : (uint8_t)EX_KIND_FILE;
}

/* A node is live when it is not in the bin and no ancestor is: deleting a
 * folder must hide everything below it without walking the subtree, and a
 * restore must bring the whole folder back the same way. */
static inline int ex_live(const ex_state_t *st, uint32_t id)
{
    uint32_t guard = 0;
    if (!ex_id_ok(id))
        return 0;
    if (st->deleted[id])
        return 0;
    while (ex_id_ok(id) && ex_nodes[id].parent != (uint8_t)EX_NONE && guard++ < (uint32_t)EX_NODES)
    {
        id = ex_nodes[id].parent;
        if (st->deleted[id])
            return 0;
    }
    return 1;
}

static inline int ex_is_folder(uint32_t id)
{
    uint8_t k = ex_kind(id);
    return k != (uint8_t)EX_KIND_FILE;
}

/* Number of live children, and the n-th live child (row order). */
static inline uint32_t ex_child_count(const ex_state_t *st, uint32_t folder)
{
    uint32_t i, n = 0;
    for (i = 0; i < (uint32_t)EX_NODES; i++) /* bound: EX_NODES */
        if (ex_nodes[i].parent == (uint8_t)folder && ex_live(st, i))
            n++;
    return n;
}

static inline uint32_t ex_child_nth(const ex_state_t *st, uint32_t folder, uint32_t n)
{
    uint32_t i, seen = 0;
    for (i = 0; i < (uint32_t)EX_NODES; i++) /* bound: EX_NODES */
    {
        if (ex_nodes[i].parent != (uint8_t)folder || !ex_live(st, i))
            continue;
        if (seen == n)
            return i;
        seen++;
    }
    return (uint32_t)EX_NONE;
}

/* Path shown in the address bar: "/" at the root, "/bin", "/etc/..." below
 * it. Built into a caller buffer so the painter never allocates. Returns the
 * length written (excluding the NUL), truncated to cap-1. */
static inline uint32_t ex_path(const ex_state_t *st, char *buf, uint32_t cap)
{
    uint32_t chain[8], depth = 0, id = st->folder, len = 0, i;
    if (!ex_id_ok(id) || cap == 0u)
        return 0u;
    buf[len++] = '/';
    if (id == 0u /* the root */)
    {
        if (len < cap)
            buf[len] = '\0';
        return (len < cap) ? len : cap - 1u;
    }
    /* Walk up to (but not including) the root: the root's own name is the
     * leading slash already written above. */
    while (id != 0u && ex_nodes[id].parent != (uint8_t)EX_NONE && depth < 8u)
    {
        chain[depth++] = id;
        id = ex_nodes[id].parent;
    }
    while (depth-- > 0u)
    {
        const char *s = ex_nodes[chain[depth]].name;
        if (depth != 0u || len != 1u)
        {
            if (len + 1u < cap)
                buf[len++] = '/';
        }
        for (i = 0; s[i] != '\0' && len + 1u < cap; i++) /* bound: cap */
            buf[len++] = s[i];
    }
    buf[len] = '\0';
    return len;
}

/* Navigation. `ex_goto` remembers the folder it left, so Back is a pop and
 * Up is a goto of the parent; the root has no parent and never moves. */
static inline void ex_goto(ex_state_t *st, uint32_t id)
{
    if (!ex_id_ok(id) || !ex_live(st, id) || !ex_is_folder(id) || id == (uint32_t)st->folder)
        return;
    if (st->hist_n < (uint8_t)EX_NODES)
        st->hist[st->hist_n++] = st->folder;
    st->folder = (uint8_t)id;
}

static inline int ex_can_up(const ex_state_t *st)
{
    return ex_nodes[st->folder].parent != (uint8_t)EX_NONE;
}

static inline int ex_can_back(const ex_state_t *st)
{
    return st->hist_n != 0u;
}

static inline void ex_up(ex_state_t *st)
{
    if (ex_can_up(st))
        ex_goto(st, ex_nodes[st->folder].parent);
}

static inline void ex_back(ex_state_t *st)
{
    if (ex_can_back(st))
        st->folder = st->hist[--st->hist_n];
}

#endif /* EX_STATE_H */
