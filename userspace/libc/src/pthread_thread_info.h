/*
 * pthread_thread_info.h - tryjoin, thread names and pthread_getattr_np.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_THREAD_INFO_H
#define LIBC_PTHREAD_THREAD_INFO_H

/* ---- tryjoin / names / getattr ---- */

int pthread_tryjoin_np(pthread_t t, void **ret) {
    ml_thread_t *th;
#ifdef __riscv
    int status;
#endif
    ml_spin_lock(&ml_threads_lock);
    th = ml_lookup(t);
    if (!th || th->detached) {
        ml_spin_unlock(&ml_threads_lock);
        errno = EINVAL;
        return EINVAL;
    }
#ifdef __riscv
    {
        int tid = th->tid;
        ml_spin_unlock(&ml_threads_lock);
        if (tid <= 0) {
            errno = ESRCH;
            return ESRCH;
        }
        {
            long r = __ml_call6(LX_SYS_wait4, (long)tid, (long)&status,
                                (long)WNOHANG, 0, 0, 0);
            if (r == 0) return EBUSY; /* still running */
            if (__ml_ret(r) != 0 && errno != ECHILD) return errno;
        }
        ml_spin_lock(&ml_threads_lock);
        th = ml_lookup(t);
        if (th) {
            if (ret) *ret = th->ret;
            if (th->stack && th->stacksize)
                munmap(th->stack, th->stacksize);
            ml_slot_clear_locked(th);
        }
        ml_spin_unlock(&ml_threads_lock);
        return 0;
    }
#else
    if (!th->done) {
        ml_spin_unlock(&ml_threads_lock);
        return EBUSY;
    }
    ml_spin_unlock(&ml_threads_lock);
    {
        void *rv = 0;
        int rc = pthread_join(t, &rv);
        if (rc != 0) return rc;
        if (ret) *ret = rv;
        return 0;
    }
#endif
}

int pthread_setname_np(pthread_t t, const char *name) {
    ml_thread_t *th;
    size_t n;
    if (!name) {
        errno = EINVAL;
        return EINVAL;
    }
    n = strlen(name);
    if (n >= sizeof(ml_threads[0].name)) {
        errno = ERANGE;
        return ERANGE;
    }
    ml_spin_lock(&ml_threads_lock);
    th = ml_lookup(t);
    if (!th) {
        ml_spin_unlock(&ml_threads_lock);
        errno = ESRCH;
        return ESRCH;
    }
    memcpy(th->name, name, n + 1);
    ml_spin_unlock(&ml_threads_lock);
    return 0;
}

int pthread_getname_np(pthread_t t, char *buf, size_t n) {
    ml_thread_t *th;
    if (!buf || n == 0) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&ml_threads_lock);
    th = ml_lookup(t);
    if (!th) {
        ml_spin_unlock(&ml_threads_lock);
        errno = ESRCH;
        return ESRCH;
    }
    {
        size_t m = strlen(th->name) + 1;
        if (m > n) {
            ml_spin_unlock(&ml_threads_lock);
            errno = ERANGE;
            return ERANGE;
        }
        memcpy(buf, th->name, m);
    }
    ml_spin_unlock(&ml_threads_lock);
    return 0;
}

int pthread_getattr_np(pthread_t t, pthread_attr_t *a) {
    ml_thread_t *th;
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    ml_spin_lock(&ml_threads_lock);
    th = ml_lookup(t);
    if (!th) {
        ml_spin_unlock(&ml_threads_lock);
        errno = ESRCH;
        return ESRCH;
    }
    a->stacksize = th->stacksize ? th->stacksize : ML_PTHREAD_STACK;
    a->guardsize = 4096;
    a->detached = th->detached;
    a->scope = PTHREAD_SCOPE_SYSTEM;
    a->inherit = PTHREAD_INHERIT_SCHED;
    a->policy = 0;
    a->stackaddr = th->stack;
    ml_spin_unlock(&ml_threads_lock);
    return 0;
}


#endif /* LIBC_PTHREAD_THREAD_INFO_H */
