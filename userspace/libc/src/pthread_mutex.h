/*
 * pthread_mutex.h - mutex and mutex-attribute operations.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_MUTEX_H
#define LIBC_PTHREAD_MUTEX_H

/* ---- mutexes (recursive/errorcheck enforced via owner+count) ---- */

int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *a) {
    if (!m) {
        errno = EINVAL;
        return EINVAL;
    }
    m->lock = 0;
    m->kind = a ? a->type : 0;
    m->owner = 0;
    m->count = 0;
    return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *m) {
    if (!m) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

static int ml_mutex_claim(pthread_mutex_t *m, int blocking,
                          long long deadline_ns, int use_deadline) {
    int me = ml_tid();
    for (;;) {
        if (!__sync_lock_test_and_set(&m->lock, 1)) {
            m->owner = me;
            m->count = 1;
            return 0;
        }
        if (m->kind == PTHREAD_MUTEX_RECURSIVE && m->owner == me) {
            /* Already ours: no atomic needed, we hold the lock word
             * only conceptually; bump the count. The lock word stays
             * set (we set it), so just count. */
            m->count++;
            return 0;
        }
        if (m->kind == PTHREAD_MUTEX_ERRORCHECK && m->owner == me)
            return EDEADLK;
        if (!blocking) return EBUSY;
        if (use_deadline) {
            struct timespec now;
            long long now_ns;
            clock_gettime(CLOCK_REALTIME, &now);
            now_ns = now.tv_sec * 1000000000LL + now.tv_nsec;
            if (now_ns >= deadline_ns) return ETIMEDOUT;
        }
        sched_yield();
    }
}

int pthread_mutex_lock(pthread_mutex_t *m) {
    if (!m) {
        errno = EINVAL;
        return EINVAL;
    }
    return ml_mutex_claim(m, 1, 0, 0);
}

int pthread_mutex_trylock(pthread_mutex_t *m) {
    if (!m) {
        errno = EINVAL;
        return EINVAL;
    }
    return ml_mutex_claim(m, 0, 0, 0);
}

int pthread_mutex_timedlock(pthread_mutex_t *m, const struct timespec *ts) {
    long long deadline;
    if (!m || !ts || ts->tv_nsec < 0 || ts->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return EINVAL;
    }
    deadline = ts->tv_sec * 1000000000LL + ts->tv_nsec;
    return ml_mutex_claim(m, 1, deadline, 1);
}

int pthread_mutex_unlock(pthread_mutex_t *m) {
    int me;
    if (!m) {
        errno = EINVAL;
        return EINVAL;
    }
    me = ml_tid();
    if (m->kind == PTHREAD_MUTEX_ERRORCHECK && m->owner != me)
        return EPERM;
    if ((m->kind == PTHREAD_MUTEX_RECURSIVE ||
         m->kind == PTHREAD_MUTEX_ERRORCHECK) &&
        m->count > 1 && m->owner == me) {
        m->count--;
        return 0;
    }
    m->owner = 0;
    m->count = 0;
    ml_spin_unlock(&m->lock);
    return 0;
}

int pthread_mutex_consistent(pthread_mutex_t *m) {
    if (!m) {
        errno = EINVAL;
        return EINVAL;
    }
    /* No robust mutexes here, so consistency always holds. */
    return 0;
}

int pthread_mutexattr_init(pthread_mutexattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    a->pshared = PTHREAD_PROCESS_PRIVATE;
    a->type = PTHREAD_MUTEX_DEFAULT;
    a->protocol = PTHREAD_PRIO_NONE;
    a->prioceiling = 0;
    return 0;
}

int pthread_mutexattr_destroy(pthread_mutexattr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_mutexattr_settype(pthread_mutexattr_t *a, int t) {
    if (!a || t < 0 || t > 2) {
        errno = EINVAL;
        return EINVAL;
    }
    a->type = t;
    return 0;
}

int pthread_mutexattr_gettype(const pthread_mutexattr_t *a, int *t) {
    if (!a || !t) {
        errno = EINVAL;
        return EINVAL;
    }
    *t = a->type;
    return 0;
}

int pthread_mutexattr_setpshared(pthread_mutexattr_t *a, int s) {
    if (!a || (s != PTHREAD_PROCESS_PRIVATE && s != PTHREAD_PROCESS_SHARED)) {
        errno = EINVAL;
        return EINVAL;
    }
    /* The yield-spin word is just memory, so shared mappings work by
     * construction; the flag is stored and honored as equivalent. */
    a->pshared = s;
    return 0;
}

int pthread_mutexattr_getpshared(const pthread_mutexattr_t *a, int *s) {
    if (!a || !s) {
        errno = EINVAL;
        return EINVAL;
    }
    *s = a->pshared;
    return 0;
}

int pthread_mutexattr_setprotocol(pthread_mutexattr_t *a, int p) {
    if (!a || p < PTHREAD_PRIO_NONE || p > PTHREAD_PRIO_PROTECT) {
        errno = EINVAL;
        return EINVAL;
    }
    /* Single-hart EDF: no priority inversion to inherit through; the
     * protocol is recorded and reported back exactly. */
    a->protocol = p;
    return 0;
}

int pthread_mutexattr_getprotocol(const pthread_mutexattr_t *a, int *p) {
    if (!a || !p) {
        errno = EINVAL;
        return EINVAL;
    }
    *p = a->protocol;
    return 0;
}

int pthread_mutexattr_setprioceiling(pthread_mutexattr_t *a, int c) {
    if (!a || c < 0 || c > 255) {
        errno = EINVAL;
        return EINVAL;
    }
    a->prioceiling = c;
    return 0;
}

int pthread_mutexattr_getprioceiling(const pthread_mutexattr_t *a, int *c) {
    if (!a || !c) {
        errno = EINVAL;
        return EINVAL;
    }
    *c = a->prioceiling;
    return 0;
}


#endif /* LIBC_PTHREAD_MUTEX_H */
