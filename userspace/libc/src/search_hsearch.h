/*
 * search_hsearch.h - open-addressing global hash table.
 *
 * Verbatim split from search.c; included only by search.c in the
 * libc single-TU build. Not standalone: shares search-family state
 * and helpers defined in earlier unity headers.
 */
#ifndef LIBC_SEARCH_HSEARCH_H
#define LIBC_SEARCH_HSEARCH_H

/* ---- hsearch (open addressing, single global table) ---- */

static ENTRY *ml_htab = 0;
static size_t ml_hn = 0;

static unsigned long ml_hash(const char *s) {
    unsigned long h = 5381;
    while (*s) h = h * 33 + (unsigned char)*s++;
    return h;
}

int hcreate(size_t nel) {
    size_t n = 16;
    if (ml_htab) {
        errno = EEXIST;
        return 0;
    }
    if (nel == 0) nel = 1;
    while (n < nel * 2) n *= 2;
    ml_htab = calloc(n, sizeof(ENTRY));
    if (!ml_htab) return 0;
    ml_hn = n;
    return 1;
}

void hdestroy(void) {
    free(ml_htab);
    ml_htab = 0;
    ml_hn = 0;
}

ENTRY *hsearch(ENTRY item, ACTION action) {
    size_t i, h;
    if (!ml_htab || !item.key) {
        errno = ESRCH;
        return 0;
    }
    h = ml_hash(item.key) & (ml_hn - 1);
    for (i = 0; i < ml_hn; i++) {
        size_t k = (h + i) & (ml_hn - 1);
        if (!ml_htab[k].key) {
            if (action == ENTER) {
                ml_htab[k].key = item.key;
                ml_htab[k].data = item.data;
                return &ml_htab[k];
            }
            errno = ESRCH;
            return 0;
        }
        if (strcmp(ml_htab[k].key, item.key) == 0) return &ml_htab[k];
    }
    errno = ENOMEM;
    return 0;
}

#endif /* LIBC_SEARCH_HSEARCH_H */
