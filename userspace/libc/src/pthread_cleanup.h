/*
 * pthread_cleanup.h - per-thread cleanup stack.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_CLEANUP_H
#define LIBC_PTHREAD_CLEANUP_H

/* ---- cleanup stack (per-thread LIFO via tid-keyed table) ---- */

#define ML_CLEANUP_MAX 16
static struct {
    int tid;
    __ml_cleanup_t *top;
} ml_cleanups[ML_PTHREAD_MAX];
static int ml_cleanup_lock = 0;

static __ml_cleanup_t **ml_cleanup_top(void) {
    int me = ml_tid(), i;
    ml_spin_lock(&ml_cleanup_lock);
    for (i = 0; i < ML_PTHREAD_MAX; i++) {
        if (ml_cleanups[i].tid == me) {
            ml_spin_unlock(&ml_cleanup_lock);
            return &ml_cleanups[i].top;
        }
        if (ml_cleanups[i].tid == 0) {
            ml_cleanups[i].tid = me;
            ml_cleanups[i].top = 0;
            ml_spin_unlock(&ml_cleanup_lock);
            return &ml_cleanups[i].top;
        }
    }
    ml_spin_unlock(&ml_cleanup_lock);
    return 0;
}

void __ml_cleanup_push(__ml_cleanup_t *c, void (*fn)(void *), void *arg) {
    __ml_cleanup_t **top = ml_cleanup_top();
    c->fn = fn;
    c->arg = arg;
    ml_spin_lock(&ml_cleanup_lock);
    if (top) {
        c->next = *top;
        *top = c;
    } else {
        c->next = 0;
    }
    ml_spin_unlock(&ml_cleanup_lock);
}

void __ml_cleanup_pop(__ml_cleanup_t *c, int execute) {
    __ml_cleanup_t **top = ml_cleanup_top();
    ml_spin_lock(&ml_cleanup_lock);
    if (top && *top == c) *top = c->next;
    ml_spin_unlock(&ml_cleanup_lock);
    if (execute && c->fn) c->fn(c->arg);
}

#endif /* LIBC_PTHREAD_CLEANUP_H */
