/*
 * pthread_atfork.h - atfork handlers and advisory concurrency level.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_ATFORK_H
#define LIBC_PTHREAD_ATFORK_H

/* ---- atfork ---- */

#define ML_ATFORK_MAX 32
static struct {
    void (*prepare)(void);
    void (*parent)(void);
    void (*child)(void);
} ml_atfork[ML_ATFORK_MAX];
static int ml_atfork_n = 0;
static int ml_atfork_lock = 0;

int pthread_atfork(void (*prepare)(void), void (*parent)(void),
                   void (*child)(void)) {
    int r = 0;
    ml_spin_lock(&ml_atfork_lock);
    if (ml_atfork_n >= ML_ATFORK_MAX) r = ENOMEM;
    else {
        ml_atfork[ml_atfork_n].prepare = prepare;
        ml_atfork[ml_atfork_n].parent = parent;
        ml_atfork[ml_atfork_n].child = child;
        ml_atfork_n++;
    }
    ml_spin_unlock(&ml_atfork_lock);
    if (r) errno = r;
    return r;
}

void __ml_atfork_prepare(void) {
    int i;
    /* LIFO: last registered prepares first. */
    for (i = ml_atfork_n - 1; i >= 0; i--)
        if (ml_atfork[i].prepare) ml_atfork[i].prepare();
}

void __ml_atfork_parent(void) {
    int i;
    for (i = 0; i < ml_atfork_n; i++)
        if (ml_atfork[i].parent) ml_atfork[i].parent();
}

void __ml_atfork_child(void) {
    int i;
    for (i = 0; i < ml_atfork_n; i++)
        if (ml_atfork[i].child) ml_atfork[i].child();
}

/* ---- concurrency level (advisory, stored) ---- */

static int ml_concurrency = 0;

int pthread_getconcurrency(void) { return ml_concurrency; }

int pthread_setconcurrency(int n) {
    if (n < 0) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_concurrency = n;
    return 0;
}


#endif /* LIBC_PTHREAD_ATFORK_H */
