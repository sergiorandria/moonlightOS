/*
 * search_tsearch.h - unbalanced binary search tree and traversal.
 *
 * Verbatim split from search.c; included only by search.c in the
 * libc single-TU build. Not standalone: shares search-family state
 * and helpers defined in earlier unity headers.
 */
#ifndef LIBC_SEARCH_TSEARCH_H
#define LIBC_SEARCH_TSEARCH_H

/* ---- tsearch (unbalanced BST is fine; rotations not required) ---- */

typedef struct tnode {
    const void *key;
    struct tnode *l, *r;
} tnode_t;

void *tsearch(const void *key, void **rootp,
              int (*compar)(const void *, const void *)) {
    tnode_t **p = (tnode_t **)rootp, *n;
    if (!rootp || !compar) return 0;
    while (*p) {
        int c = compar(key, (*p)->key);
        if (c == 0) return *p;
        p = c < 0 ? &(*p)->l : &(*p)->r;
    }
    n = malloc(sizeof(*n));
    if (!n) return 0;
    n->key = key;
    n->l = n->r = 0;
    *p = n;
    return n;
}

void *tfind(const void *key, void *const *rootp,
            int (*compar)(const void *, const void *)) {
    const tnode_t *p;
    if (!rootp || !compar) return 0;
    p = *(const tnode_t *const *)rootp;
    while (p) {
        int c = compar(key, p->key);
        if (c == 0) return (void *)p;
        p = c < 0 ? p->l : p->r;
    }
    return 0;
}

void *tdelete(const void *key, void **rootp,
              int (*compar)(const void *, const void *)) {
    tnode_t **p, *t, *rep, **repp;
    if (!rootp || !compar) return 0;
    p = (tnode_t **)rootp;
    while (*p) {
        int c = compar(key, (*p)->key);
        if (c == 0) break;
        p = c < 0 ? &(*p)->l : &(*p)->r;
    }
    if (!*p) return 0;
    t = *p;
    if (!t->l) {
        *p = t->r;
    } else if (!t->r) {
        *p = t->l;
    } else {
        /* Both children: splice the left subtree onto the
         * leftmost node of the right subtree. */
        repp = &t->r;
        while ((*repp)->l) repp = &(*repp)->l;
        rep = *repp;
        *repp = rep->r;
        rep->l = t->l;
        rep->r = t->r;
        *p = rep;
    }
    {
        const void *k = t->key;
        free(t);
        return (void *)k;
    }
}

static void ml_twalk(const tnode_t *p,
                     void (*action)(const void *, VISIT, int), int depth) {
    if (!p) return;
    if (p->l || p->r) action(p, preorder, depth);
    else action(p, leaf, depth);
    if (p->l) ml_twalk(p->l, action, depth + 1);
    if (p->l || p->r) action(p, postorder, depth);
    if (p->r) ml_twalk(p->r, action, depth + 1);
    if (p->l || p->r) action(p, endorder, depth);
}

void twalk(const void *root, void (*action)(const void *, VISIT, int)) {
    if (root && action) ml_twalk(root, action, 0);
}

#endif /* LIBC_SEARCH_TSEARCH_H */
