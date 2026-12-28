/*
 * stdlib_malloc.h - K&R free-list allocator: malloc, free, calloc and realloc.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_MALLOC_H
#define LIBC_STDLIB_MALLOC_H

/* ---- malloc (K&R free-list over sbrk) ---- */

typedef struct __ML_HDR {
    struct __ML_HDR *next;
    size_t units;   /* payload units after this header */
    uint32_t magic; /* ML_HDR_INUSE / ML_HDR_FREE (see ml_hdr_ok) */
} __ML_HDR;

/* R3.2/N9: `magic` turns free() from an "assume the caller is right"
 * linkage into a checked one. Without it a double free (or a free of a
 * pointer that never came from malloc) writes a bogus block into the
 * circular free list and the next two allocations overlap. The kernel
 * answers a bad capability with a refusal; the allocator now does the
 * same: an unverifiable header is a no-op, not corruption. */
#define ML_HDR_INUSE 0x4d4c4e31u /* "MLN1" */
#define ML_HDR_FREE 0x4d4c4631u  /* "MLF1" */

#define ML_UNIT sizeof(__ML_HDR)
#define ML_MIN_UNITS 64

static __ML_HDR ml_base = {&ml_base, 0, ML_HDR_FREE};
static __ML_HDR *ml_freep = 0;
static size_t ml_heap_total = 0; /* bytes ever requested from sbrk */
static uintptr_t ml_heap_lo = 0; /* [lo, hi): arena handed out by sbrk */
static uintptr_t ml_heap_hi = 0;

/* R3.2: the heap is shared by real threads, so every free-list mutation
 * is serialized. A spinlock is enough: critical sections are a few
 * pointer writes, U-mode runs on one hart, and the A extension is part
 * of every build target (-march=rv64imac / host x86). No allocating call
 * is made while the lock is held (sbrk is a raw syscall), so it cannot
 * self-deadlock. */
static volatile int ml_lock_word = 0;

static void ml_lock(void) {
    while (__atomic_exchange_n(&ml_lock_word, 1, __ATOMIC_ACQUIRE)) {
        /* spin; the holder is a handful of instructions away */
    }
}

static void ml_unlock(void) {
    __atomic_store_n(&ml_lock_word, 0, __ATOMIC_RELEASE);
}

/* Aligned-block registry (payload -> malloc base; free() consults it).
 * Bounded: posix_memalign fails ENOMEM when full (documented). `align`
 * is kept so realloc can rebuild an aligned block with the same
 * alignment (R3.2/N8). */
#define ML_ALIGNED_MAX 64
static struct {
    void *aligned;
    void *raw;
    size_t align;
} ml_al_tab[ML_ALIGNED_MAX];
static int ml_al_n = 0;

/* Caller must hold ml_lock. Returns the table index or -1. */
static int ml_al_find(void *aligned) {
    int i;
    for (i = 0; i < ml_al_n; i++)
        if (ml_al_tab[i].aligned == aligned) return i;
    return -1;
}

/* Caller must hold ml_lock. A header is trusted only when it lies inside
 * the arena this allocator got from sbrk() AND carries the expected
 * magic. The range test runs first and alone, so a wild pointer is
 * rejected without ever being dereferenced. */
static int ml_hdr_ok(__ML_HDR *h, uint32_t magic) {
    if (ml_heap_lo == 0) return 0;
    if ((uintptr_t)h < ml_heap_lo) return 0;
    if ((uintptr_t)h + ML_UNIT > ml_heap_hi) return 0;
    return h->magic == magic;
}

/* Link a free block into the circular list (coalescing neighbors).
 * Takes the HEADER pointer: callers convert payload <-> header with an
 * explicit round trip through uintptr_t so -Wfree-nonheap-object (which
 * flags the classic K&R free(p+1) idiom under -Werror) stays quiet. */
static void ml_link(__ML_HDR *bp) {
    __ML_HDR *p;
    for (p = ml_freep ? ml_freep : &ml_base; !(bp > p && bp < p->next);
         p = p->next) {
        if (p >= p->next && (bp > p || bp < p->next)) break;
    }
    if (bp + bp->units == p->next) {
        bp->units += p->next->units;
        bp->next = p->next->next;
    } else {
        bp->next = p->next;
    }
    if (p + p->units == bp) {
        p->units += bp->units;
        p->next = bp->next;
    } else {
        p->next = bp;
    }
    ml_freep = p;
}

static __ML_HDR *ml_more(size_t units) {
    __ML_HDR *p;
    if (units < ML_MIN_UNITS) units = ML_MIN_UNITS;
    /* sbrk takes a signed byte count and the arena arithmetic must not
     * wrap: refuse a request that cannot be expressed. */
    if (units > (size_t)INTPTR_MAX / ML_UNIT) return 0;
    p = sbrk((intptr_t)(units * ML_UNIT));
    if (p == (void *)-1) return 0;
    /* The arena is a single contiguous sbrk region, so the first chunk
     * fixes lo and each new chunk can only extend hi. */
    if (ml_heap_lo == 0) ml_heap_lo = (uintptr_t)p;
    if ((uintptr_t)p + units * ML_UNIT > ml_heap_hi)
        ml_heap_hi = (uintptr_t)p + units * ML_UNIT;
    p->units = units;
    p->magic = ML_HDR_FREE;
    ml_heap_total += units * ML_UNIT;
    ml_link(p);
    return ml_freep;
}

void *malloc(size_t n) {
    __ML_HDR *prev, *p;
    size_t units;
    if (n == 0) n = 1;
    /* R3.2/N1: reject a size whose header arithmetic wraps. Without this
     * the unit count collapses and malloc returns a block far smaller
     * than n, which the caller then overruns. */
    if (n > (size_t)-1 - ML_UNIT) {
        errno = ENOMEM;
        return 0;
    }
    units = (n + ML_UNIT - 1) / ML_UNIT + 1;
    ml_lock();
    if (ml_freep == 0) ml_base.next = ml_freep = prev = &ml_base;
    else prev = ml_freep;
    for (p = prev->next;; prev = p, p = p->next) {
        if (p->units >= units) {
            if (p->units == units) {
                prev->next = p->next;
            } else {
                p->units -= units;
                p += p->units;
                p->units = units;
            }
            ml_freep = prev;
            p->magic = ML_HDR_INUSE;
            p->next = 0;
            ml_unlock();
            return (void *)(p + 1);
        }
        if (p == ml_freep) {
            p = ml_more(units);
            if (!p) {
                errno = ENOMEM;
                ml_unlock();
                return 0;
            }
        }
    }
}

void free(void *ap) {
    __ML_HDR *bp;
    int i;
    if (!ap) return;
    ml_lock();
    /* Aligned blocks (posix_memalign/aligned_alloc) are registered
     * below: translate back to the malloc'd base first. */
    i = ml_al_find(ap);
    if (i >= 0) {
        ap = ml_al_tab[i].raw;
        ml_al_tab[i] = ml_al_tab[--ml_al_n];
    }
    bp = (__ML_HDR *)(uintptr_t)ap - 1;
    if (!ml_hdr_ok(bp, ML_HDR_INUSE)) {
        /* Double free, a foreign pointer, or a header whose lifetime the
         * caller got wrong: refuse instead of linking a phantom block
         * into the free list. */
        errno = EINVAL;
        ml_unlock();
        return;
    }
    bp->magic = ML_HDR_FREE;
    ml_link(bp);
    ml_unlock();
}

void *calloc(size_t n, size_t sz) {
    size_t total;
    void *p;
    if (n != 0 && sz > (size_t)-1 / n) {
        errno = ENOMEM;
        return 0;
    }
    total = n * sz;
    p = malloc(total);
    if (p) memset(p, 0, total);
    return p;
}

void *realloc(void *p, size_t n) {
    __ML_HDR *bp;
    size_t old;
    size_t delta;
    void *q;
    void *raw;
    size_t align;
    int i;
    if (!p) return malloc(n);
    if (n == 0) {
        free(p);
        return 0;
    }
    /* An aligned pointer has no header at p-1 (the header lives at the
     * raw base registered by posix_memalign). Reading p-1 would treat
     * alignment slack as a block size and corrupt the heap (R3.2/N8):
     * translate first, then rebuild with the same alignment. */
    ml_lock();
    i = ml_al_find(p);
    if (i >= 0) {
        raw = ml_al_tab[i].raw;
        align = ml_al_tab[i].align;
        delta = (size_t)((uintptr_t)p - (uintptr_t)raw);
    } else {
        raw = p;
        align = 0;
        delta = 0;
    }
    bp = (__ML_HDR *)(uintptr_t)raw - 1;
    /* Reallocating a freed (or foreign) pointer would read `units` out of
     * whatever now occupies that memory and size the copy from it. */
    if (!ml_hdr_ok(bp, ML_HDR_INUSE)) {
        errno = EINVAL;
        ml_unlock();
        return 0;
    }
    old = (bp->units - 1) * ML_UNIT; /* payload capacity of the raw block */
    if (delta < old) old -= delta;   /* bytes usable from the aligned p */
    else old = 0;
    ml_unlock();
    if (old >= n) return p;          /* shrink/no-op: contents + alignment kept */
    if (align != 0) {
        if (posix_memalign(&q, align, n) != 0) {
            errno = ENOMEM;
            return 0;
        }
    } else {
        q = malloc(n);
        if (!q) return 0;
    }
    memcpy(q, p, old < n ? old : n);
    free(p);
    return q;
}


#endif /* LIBC_STDLIB_MALLOC_H */
