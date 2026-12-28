/*
 * stdlib_qsort.h - LCG rand and qsort.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_QSORT_H
#define LIBC_STDLIB_QSORT_H

/* ---- rand (LCG, deterministic seed: NOT crypto, documented) ---- */

static unsigned long ml_rand_state = 1;

int rand(void) {
    ml_rand_state = ml_rand_state * 1103515245u + 12345u;
    return (int)((ml_rand_state >> 16) & RAND_MAX);
}

void srand(unsigned seed) { ml_rand_state = seed ? seed : 1; }

/* ---- qsort (insertion for tiny, quicksort above) ---- */

static void ml_swap(unsigned char *a, unsigned char *b, size_t sz) {
    size_t i;
    for (i = 0; i < sz; i++) {
        unsigned char t = a[i];
        a[i] = b[i];
        b[i] = t;
    }
}

void qsort(void *base, size_t n, size_t sz,
           int (*cmp)(const void *, const void *)) {
    unsigned char *b = base;
    if (n < 2 || sz == 0) return;
    if (n < 16) {
        size_t i, j;
        for (i = 1; i < n; i++)
            for (j = i; j > 0 && cmp(b + j * sz, b + (j - 1) * sz) < 0;
                 j--)
                ml_swap(b + j * sz, b + (j - 1) * sz, sz);
        return;
    }
    {
        /* Lomuto on the middle pivot (recursion depth bounded by halves). */
        size_t lo = 0, hi = n - 1, i;
        ml_swap(b + (n / 2) * sz, b + hi * sz, sz);
        for (i = lo; i < hi; i++)
            if (cmp(b + i * sz, b + hi * sz) < 0) {
                ml_swap(b + i * sz, b + lo * sz, sz);
                lo++;
            }
        ml_swap(b + lo * sz, b + hi * sz, sz);
        qsort(b, lo, sz, cmp);
        qsort(b + (lo + 1) * sz, n - lo - 1, sz, cmp);
    }
}


#endif /* LIBC_STDLIB_QSORT_H */
