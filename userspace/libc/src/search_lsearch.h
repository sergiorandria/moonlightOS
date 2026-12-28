/*
 * search_lsearch.h - linear search and insertion over caller arrays.
 *
 * Verbatim split from search.c; included only by search.c in the
 * libc single-TU build. Not standalone: shares search-family state
 * and helpers defined in earlier unity headers.
 */
#ifndef LIBC_SEARCH_LSEARCH_H
#define LIBC_SEARCH_LSEARCH_H

/* ---- lsearch / lfind (linear over caller array) ---- */

void *lsearch(const void *key, void *base, size_t *nelp, size_t width,
              int (*compar)(const void *, const void *)) {
    size_t i;
    char *b;
    if (!key || !base || !nelp || !width || !compar) return 0;
    b = base;
    for (i = 0; i < *nelp; i++)
        if (compar(key, b + i * width) == 0) return b + i * width;
    memcpy(b + (*nelp) * width, key, width);
    (*nelp)++;
    return b + (*nelp - 1) * width;
}

void *lfind(const void *key, const void *base, size_t *nelp, size_t width,
            int (*compar)(const void *, const void *)) {
    size_t i;
    const char *b;
    if (!key || !base || !nelp || !width || !compar) return 0;
    b = base;
    for (i = 0; i < *nelp; i++)
        if (compar(key, b + i * width) == 0)
            return (void *)(b + i * width);
    return 0;
}

#endif /* LIBC_SEARCH_LSEARCH_H */
