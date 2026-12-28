/*
 * stdlib_malloc_info.h - allocator introspection and mallopt.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_MALLOC_INFO_H
#define LIBC_STDLIB_MALLOC_INFO_H

/* ---- allocator introspection (malloc.h) ---- */

#include <malloc.h>

size_t malloc_usable_size(void *p) {
    __ML_HDR *h;
    void *raw = p;
    size_t delta = 0;
    size_t u;
    int i;
    if (!p) return 0;
    ml_lock();
    i = ml_al_find(p);
    if (i >= 0) {
        raw = ml_al_tab[i].raw;
        delta = (size_t)((uintptr_t)p - (uintptr_t)raw);
    }
    h = (__ML_HDR *)raw - 1;
    if (!ml_hdr_ok(h, ML_HDR_INUSE)) {
        ml_unlock();
        return 0;
    }
    u = (h->units - 1) * ML_UNIT; /* payload capacity, excluding header */
    if (delta < u) u -= delta;
    else u = 0;
    ml_unlock();
    return u;
}

struct mallinfo mallinfo(void) {
    struct mallinfo mi;
    __ML_HDR *p;
    size_t free_bytes = 0;
    int free_blks = 0;
    memset(&mi, 0, sizeof(mi));
    ml_lock();
    if (ml_freep) {
        p = ml_freep;
        do {
            p = p->next;
            if (p == &ml_base) continue;
            free_blks++;
            free_bytes += p->units * ML_UNIT;
        } while (p != ml_freep);
    }
    mi.arena = (int)ml_heap_total;
    mi.ordblks = free_blks;
    mi.fordblks = (int)free_bytes;
    mi.uordblks = (int)(ml_heap_total > free_bytes
                            ? ml_heap_total - free_bytes
                            : 0);
    mi.keepcost = mi.fordblks;
    ml_unlock();
    return mi;
}

static int ml_mallopt_tab[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0};

static int ml_mallopt_slot(int param) {
    switch (param) {
    case M_MXFAST: return 0;
    case M_TRIM_THRESHOLD: return 1;
    case M_TOP_PAD: return 2;
    case M_MMAP_THRESHOLD: return 3;
    case M_MMAP_MAX: return 4;
    case M_CHECK_ACTION: return 5;
    case M_PERTURB: return 6;
    case M_ARENA_TEST: return 7;
    case M_ARENA_MAX: return 8;
    default: return -1;
    }
}

int mallopt(int param, int value) {
    /* Recorded and reported; the K&R arena honors thresholds by
     * construction (single sbrk heap, no mmap chunks to tune). */
    int slot = ml_mallopt_slot(param);
    if (slot < 0) return 0;
    ml_mallopt_tab[slot] = value;
    return 1;
}

int malloc_trim(size_t pad) {
    (void)pad;
    /* The sbrk arena grows monotonically (no bottom release); there
     * is nothing to trim, reported honestly as zero. */
    return 0;
}

void malloc_stats(void) {
    struct mallinfo mi = mallinfo();
    dprintf(2, "arena=%d free=%d used=%d blocks=%d\n", mi.arena,
            mi.fordblks, mi.uordblks, mi.ordblks);
}

#endif /* LIBC_STDLIB_MALLOC_INFO_H */
