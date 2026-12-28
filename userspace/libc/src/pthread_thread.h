/*
 * pthread_thread.h - thread create, join, detach, self, exit, cancel and kill.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_THREAD_H
#define LIBC_PTHREAD_THREAD_H

int pthread_create(pthread_t *t, const pthread_attr_t *attr,
                   void *(*fn)(void *), void *arg) {
    int i, slot = -1;
    size_t stacksize = ML_PTHREAD_STACK;
    int detached = 0;
    void *stack = 0;
    long tid;
    unsigned long flags;
    if (!t || !fn) {
        errno = EINVAL;
        return EINVAL;
    }
    if (attr) {
        if (attr->stacksize) stacksize = attr->stacksize;
        detached = attr->detached;
        if (attr->stackaddr) stack = attr->stackaddr;
    }
    if (stacksize < 8192) stacksize = 8192;
    ml_reap();
    ml_spin_lock(&ml_threads_lock);
    for (i = 0; i < ML_PTHREAD_MAX; i++) {
        if (!ml_threads[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        ml_spin_unlock(&ml_threads_lock);
        errno = EAGAIN;
        return EAGAIN;
    }
    ml_threads[slot].used = 1;
    ml_threads[slot].detached = detached;
    ml_threads[slot].done = 0;
    ml_threads[slot].fn = fn;
    ml_threads[slot].arg = arg;
    ml_threads[slot].ret = 0;
    ml_threads[slot].tid = 0;
    ml_threads[slot].name[0] = '\0';
#ifdef __riscv
    if (!stack) {
        stack = mmap(0, stacksize, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (stack == MAP_FAILED) {
            ml_slot_clear_locked(&ml_threads[slot]);
            ml_spin_unlock(&ml_threads_lock);
            errno = ENOMEM;
            return ENOMEM;
        }
        ml_threads[slot].stack = stack;
        ml_threads[slot].stacksize = stacksize;
    } else {
        ml_threads[slot].stack = 0;
        ml_threads[slot].stacksize = 0;
    }
#else
    /* Host-sim: host pthreads bring their own stacks. */
    ml_threads[slot].stack = 0;
    ml_threads[slot].stacksize = stacksize;
    (void)stack;
#endif
    ml_spin_unlock(&ml_threads_lock);
#ifdef __riscv
    /* Raw clone returns twice: parent gets tid, child lands below. */
    flags = LX_CLONE_VM | LX_CLONE_FILES | LX_CLONE_SIGHAND |
            LX_CLONE_PARENT_SETTID | LX_CLONE_CHILD_CLEARTID | 17;
    {
        void *region =
            stack ? stack : ml_threads[slot].stack;
        size_t region_size =
            stack ? stacksize : ml_threads[slot].stacksize;
        void *top = (char *)region + region_size;
        tid = __ml_call6(LX_SYS_clone, (long)flags, (long)top, 0, 0, 0,
                         0);
        if (tid == 0) {
            /* Child: enter on the fresh stack, then run. */
            __asm__ volatile("mv sp, %0\n"
                             "j ml_thread_run\n" ::"r"(top)
                             : "memory");
            for (;;) {
            }
        }
    }
#else
    /* Host-sim: birth a host thread on the slot. */
    (void)flags;
    (void)tid;
    {
        unsigned long ht = 0;
        int rc = __host_pthread_create(&ht, 0, ml_host_entry,
                                       (void *)(intptr_t)slot);
        if (rc != 0) {
            ml_spin_lock(&ml_threads_lock);
            ml_slot_clear_locked(&ml_threads[slot]);
            ml_spin_unlock(&ml_threads_lock);
            errno = rc;
            return rc;
        }
        ml_spin_lock(&ml_threads_lock);
        ml_threads[slot].htid = ht;
        ml_spin_unlock(&ml_threads_lock);
        /* PTHREAD_CREATE_DETACHED needs the host detach too; the slot is
         * reclaimed lazily by ml_reap() once the worker records done. */
        if (detached) __host_pthread_detach(ht);
        *t = (pthread_t)(slot + 1);
        return 0;
    }
#endif
    if (tid < 0 && tid >= -4095) {
        int err = (int)-tid;
        ml_spin_lock(&ml_threads_lock);
        if (ml_threads[slot].stack && ml_threads[slot].stacksize)
            munmap(ml_threads[slot].stack, ml_threads[slot].stacksize);
        ml_slot_clear_locked(&ml_threads[slot]);
        ml_spin_unlock(&ml_threads_lock);
        errno = err;
        return err;
    }
    ml_spin_lock(&ml_threads_lock);
    ml_threads[slot].tid = (int)tid;
    ml_spin_unlock(&ml_threads_lock);
    *t = (pthread_t)(slot + 1);
    return 0;
}

static ml_thread_t *ml_lookup(pthread_t t) {
    unsigned i = (unsigned)t;
    if (i == 0 || i > ML_PTHREAD_MAX) return 0;
    if (!ml_threads[i - 1].used) return 0;
    return &ml_threads[i - 1];
}

int pthread_join(pthread_t t, void **ret) {
    ml_thread_t *th;
#ifdef __riscv
    int status, tid;
    ml_spin_lock(&ml_threads_lock);
    th = ml_lookup(t);
    if (!th || th->detached) {
        ml_spin_unlock(&ml_threads_lock);
        errno = EINVAL;
        return EINVAL;
    }
    tid = th->tid;
    ml_spin_unlock(&ml_threads_lock);
    if (tid <= 0) {
        errno = ESRCH;
        return ESRCH;
    }
    while (waitpid(tid, &status, 0) < 0) {
        if (errno == ECHILD) break;
        if (errno != EINTR) return errno;
    }
#else
    unsigned long ht;
    int rc;
    ml_spin_lock(&ml_threads_lock);
    th = ml_lookup(t);
    if (!th || th->detached) {
        ml_spin_unlock(&ml_threads_lock);
        errno = EINVAL;
        return EINVAL;
    }
    ht = th->htid;
    ml_spin_unlock(&ml_threads_lock);
    rc = __host_pthread_join(ht, ret ? (void **)ret : 0);
    if (rc != 0) {
        errno = rc;
        return rc;
    }
    /* The common tail below overwrites *ret from our slot (authoritative
     * for the host-sim table). Do not take the lock here: the tail takes
     * it, and an unbalanced lock would deadlock the next join. */
#endif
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

int pthread_detach(pthread_t t) {
    int r = 0;
#ifndef __riscv
    unsigned long ht = 0;
    int have = 0;
#endif
    ml_spin_lock(&ml_threads_lock);
    {
        ml_thread_t *th = ml_lookup(t);
        if (!th)
            r = EINVAL;
        else {
            th->detached = 1;
#ifndef __riscv
            ht = th->htid;
            have = 1;
#endif
        }
    }
    ml_spin_unlock(&ml_threads_lock);
    if (r) {
        errno = r;
        return r;
    }
#ifndef __riscv
    /* Capture htid under the lock: the worker clears the slot as soon
     * as it sees detached, so a second lookup here could miss it. */
    if (have) __host_pthread_detach(ht);
#endif
    ml_reap(); /* if the thread already exited, reclaim now */
    return 0;
}

pthread_t pthread_self(void) {
    int me = ml_tid(), i;
    ml_spin_lock(&ml_threads_lock);
    for (i = 0; i < ML_PTHREAD_MAX; i++) {
        if (ml_threads[i].used && ml_threads[i].tid == me) {
            ml_spin_unlock(&ml_threads_lock);
            return (pthread_t)(i + 1);
        }
    }
    ml_spin_unlock(&ml_threads_lock);
    return (pthread_t)0;
}

int pthread_equal(pthread_t a, pthread_t b) { return a == b; }

void pthread_exit(void *ret) {
    int me = ml_tid(), i;
    ml_spin_lock(&ml_threads_lock);
    for (i = 0; i < ML_PTHREAD_MAX; i++) {
        if (ml_threads[i].used && ml_threads[i].tid == me) {
            ml_threads[i].ret = ret;
            ml_threads[i].done = 1;
            break;
        }
    }
    ml_spin_unlock(&ml_threads_lock);
    __ml_errno_forget(); /* R3.3: leaving via pthread_exit */
#ifdef __riscv
    {
        long code = 0;
        __ml_raw6(LX_SYS_exit, code, 0, 0, 0, 0, 0);
        for (;;) {
        }
    }
#else
    __host_pthread_exit(ret);
#endif
}

int pthread_cancel(pthread_t t) {
    ml_thread_t *th;
    ml_spin_lock(&ml_threads_lock);
    th = ml_lookup(t);
    ml_spin_unlock(&ml_threads_lock);
    if (!th
#ifdef __riscv
        || th->tid <= 0
#endif
    ) {
        errno = ESRCH;
        return ESRCH;
    }
#ifdef __riscv
    /* Deferred cancel: flag via SIGUSR1 is overkill here; deliver a
     * kill that the target observes at its next yield. Cancellation
     * points (cond waits, joins) check the flag. */
    if (kill(th->tid, 12) != 0) return errno;
    return 0;
#else
    {
        int rc = __host_pthread_cancel(th->htid);
        if (rc != 0) {
            errno = rc;
            return rc;
        }
        return 0;
    }
#endif
}

int pthread_kill(pthread_t t, int sig) {
    ml_thread_t *th;
    ml_spin_lock(&ml_threads_lock);
    th = ml_lookup(t);
    ml_spin_unlock(&ml_threads_lock);
    if (!th
#ifdef __riscv
        || th->tid <= 0
#endif
    ) {
        errno = ESRCH;
        return ESRCH;
    }
#ifdef __riscv
    if (kill(th->tid, sig) != 0) return errno;
    return 0;
#else
    {
        int rc = __host_pthread_kill(th->htid, sig);
        if (rc != 0) {
            errno = rc;
            return rc;
        }
        return 0;
    }
#endif
}


#endif /* LIBC_PTHREAD_THREAD_H */
