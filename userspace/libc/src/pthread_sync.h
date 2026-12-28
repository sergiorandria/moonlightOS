/*
 * pthread_sync.h - rwlocks, barriers, spinlocks and once.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_SYNC_H
#define LIBC_PTHREAD_SYNC_H

/* ---- rwlocks ---- */

int pthread_rwlock_init(pthread_rwlock_t *r, const void *a) {
    (void)a;
    if (!r) {
        errno = EINVAL;
        return EINVAL;
    }
    r->lock = 0;
    r->readers = 0;
    r->writer = 0;
    return 0;
}

int pthread_rwlock_destroy(pthread_rwlock_t *r) {
    if (!r) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_rwlock_rdlock(pthread_rwlock_t *r) {
    if (!r) {
        errno = EINVAL;
        return EINVAL;
    }
    for (;;) {
        ml_spin_lock(&r->lock);
        if (!r->writer) {
            r->readers++;
            ml_spin_unlock(&r->lock);
            return 0;
        }
        ml_spin_unlock(&r->lock);
        sched_yield();
    }
}

int pthread_rwlock_tryrdlock(pthread_rwlock_t *r) {
    int ok = 0;
    if (!r) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&r->lock);
    if (!r->writer) {
        r->readers++;
        ok = 1;
    }
    ml_spin_unlock(&r->lock);
    return ok ? 0 : EBUSY;
}

int pthread_rwlock_wrlock(pthread_rwlock_t *r) {
    if (!r) {
        errno = EINVAL;
        return EINVAL;
    }
    for (;;) {
        ml_spin_lock(&r->lock);
        if (!r->writer && r->readers == 0) {
            r->writer = 1;
            ml_spin_unlock(&r->lock);
            return 0;
        }
        ml_spin_unlock(&r->lock);
        sched_yield();
    }
}

int pthread_rwlock_trywrlock(pthread_rwlock_t *r) {
    int ok = 0;
    if (!r) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&r->lock);
    if (!r->writer && r->readers == 0) {
        r->writer = 1;
        ok = 1;
    }
    ml_spin_unlock(&r->lock);
    return ok ? 0 : EBUSY;
}

int pthread_rwlock_unlock(pthread_rwlock_t *r) {
    if (!r) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&r->lock);
    if (r->writer) r->writer = 0;
    else if (r->readers > 0) r->readers--;
    ml_spin_unlock(&r->lock);
    return 0;
}

/* ---- barriers ---- */

int pthread_barrier_init(pthread_barrier_t *b, const void *a,
                         unsigned count) {
    (void)a;
    if (!b || count == 0) {
        errno = EINVAL;
        return EINVAL;
    }
    b->lock = 0;
    b->count = 0;
    b->total = count;
    return 0;
}

int pthread_barrier_destroy(pthread_barrier_t *b) {
    if (!b) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_barrier_wait(pthread_barrier_t *b) {
    unsigned gen;
    int last;
    if (!b) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&b->lock);
    gen = b->count / b->total;
    b->count++;
    last = (b->count % b->total == 0);
    ml_spin_unlock(&b->lock);
    if (last) return PTHREAD_BARRIER_SERIAL_THREAD;
    while (__sync_fetch_and_add(&b->count, 0) / b->total == gen)
        sched_yield();
    return 0;
}

/* ---- spinlocks ---- */

int pthread_spin_init(pthread_spinlock_t *s, int p) {
    (void)p;
    if (!s) {
        errno = EINVAL;
        return EINVAL;
    }
    s->lock = 0;
    return 0;
}

int pthread_spin_destroy(pthread_spinlock_t *s) {
    if (!s) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_spin_lock(pthread_spinlock_t *s) {
    if (!s) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&s->lock);
    return 0;
}

int pthread_spin_trylock(pthread_spinlock_t *s) {
    if (!s) {
        errno = EINVAL;
        return EINVAL;
    }
    if (__sync_lock_test_and_set(&s->lock, 1)) return EBUSY;
    return 0;
}

int pthread_spin_unlock(pthread_spinlock_t *s) {
    if (!s) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_unlock(&s->lock);
    return 0;
}

/* ---- once ---- */

int pthread_once(pthread_once_t *o, void (*fn)(void)) {
    if (!o || !fn) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&o->lock);
    if (!o->done) {
        o->done = 1;
        ml_spin_unlock(&o->lock);
        fn();
        return 0;
    }
    ml_spin_unlock(&o->lock);
    return 0;
}


#endif /* LIBC_PTHREAD_SYNC_H */
