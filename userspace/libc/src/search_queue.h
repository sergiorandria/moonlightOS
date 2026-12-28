/*
 * search_queue.h - BSD insque and remque linked-list operations.
 *
 * Verbatim split from search.c; included only by search.c in the
 * libc single-TU build. Not standalone: shares search-family state
 * and helpers defined in earlier unity headers.
 */
#ifndef LIBC_SEARCH_QUEUE_H
#define LIBC_SEARCH_QUEUE_H

/* ---- insque / remque (doubly linked, BSD qelem layout) ---- */

void insque(void *elem, void *prev) {
    struct qelem *e = elem, *p = prev;
    if (!e || !p) return;
    e->q_forw = p->q_forw;
    e->q_back = p;
    if (p->q_forw) p->q_forw->q_back = e;
    p->q_forw = e;
}

void remque(void *elem) {
    struct qelem *e = elem;
    if (!e) return;
    if (e->q_forw) e->q_forw->q_back = e->q_back;
    if (e->q_back) e->q_back->q_forw = e->q_forw;
}

#endif /* LIBC_SEARCH_QUEUE_H */
