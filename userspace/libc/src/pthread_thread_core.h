/*
 * pthread_thread_core.h - thread table, spinlocks, reaping and slot trampoline.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_THREAD_CORE_H
#define LIBC_PTHREAD_THREAD_CORE_H

#define ML_PTHREAD_MAX 16
#define ML_PTHREAD_STACK (32u * 1024u)

typedef struct {
    int used;
    int detached;
    int done;
    void *ret;
    void *(*fn)(void *);
    void *arg;
    void *stack;
    size_t stacksize;
    int tid;
    char name[16];
#ifdef __riscv
    int __pad;
#else
    unsigned long htid; /* host pthread id (host-sim only) */
#endif
} ml_thread_t;

static ml_thread_t ml_threads[ML_PTHREAD_MAX];
static int ml_threads_lock = 0;

static void ml_spin_lock(int *l) {
    while (__sync_lock_test_and_set(l, 1)) sched_yield();
}

static void ml_spin_unlock(int *l) { __sync_lock_release(l); }

static int ml_tid(void) {
#ifdef __riscv
    return getpid();
#else
    return (int)__host_pthread_self();
#endif
}

/* Caller holds ml_threads_lock. */
static void ml_slot_clear_locked(ml_thread_t *th) {
    th->used = 0;
    th->detached = 0;
    th->done = 0;
    th->ret = 0;
    th->fn = 0;
    th->arg = 0;
    th->stack = 0;
    th->stacksize = 0;
    th->tid = 0;
    th->name[0] = '\0';
#ifndef __riscv
    th->htid = 0;
#endif
}

/* Release detached slots whose thread has exited. rv64 must wait4 the
 * clone child before unmapping its stack: `done` is set by the thread
 * just before it exits, so the stack is still live until wait4 reports
 * the exit. Host pthread stacks are owned by the host library, so the
 * slot is enough. Saves/restores errno (reaping is not the caller's
 * operation). */
static void ml_reap(void) {
    int saved = errno;
    int i;
    ml_spin_lock(&ml_threads_lock);
    for (i = 0; i < ML_PTHREAD_MAX; i++) {
        ml_thread_t *th = &ml_threads[i];
        if (!th->used || !th->detached || !th->done) continue;
#ifdef __riscv
        {
            int status = 0;
            long r;
            if (th->tid <= 0) continue;
            r = __ml_call6(LX_SYS_wait4, (long)th->tid, (long)&status,
                           (long)WNOHANG, 0, 0, 0);
            r = __ml_ret(r);
            if (r == 0) continue; /* still in exit */
            if (r < 0 && errno != ECHILD) continue;
            if (th->stack && th->stacksize)
                munmap(th->stack, th->stacksize);
        }
#endif
        ml_slot_clear_locked(th);
    }
    ml_spin_unlock(&ml_threads_lock);
    errno = saved;
}

/* Run the slot's start routine and record the result. Shared by the
 * rv64 clone trampoline and the host-sim thread entry. */
static void *ml_run_slot(int slot) {
    void *(*fn)(void *) = ml_threads[slot].fn;
    void *arg = ml_threads[slot].arg;
    void *r = 0;
    if (fn) r = fn(arg);
    __ml_errno_forget(); /* R3.3: release this tid's errno cell */
    ml_spin_lock(&ml_threads_lock);
    ml_threads[slot].ret = r;
    ml_threads[slot].done = 1;
    ml_spin_unlock(&ml_threads_lock);
    return r;
}

#ifndef __riscv
static void *ml_host_entry(void *v) {
    int slot = (int)(intptr_t)v;
    int me = (int)__host_pthread_self();
    ml_spin_lock(&ml_threads_lock);
    ml_threads[slot].tid = me;
    ml_spin_unlock(&ml_threads_lock);
    return ml_run_slot(slot);
}
#endif

/* Child trampoline: runs on the fresh stack (clone set sp), calls the
 * start routine, records the result, exits the thread. Global so the
 * clone-site asm can jump to it. */
void ml_thread_run(void) {
    int i, me = ml_tid(), slot = -1;
    ml_spin_lock(&ml_threads_lock);
    for (i = 0; i < ML_PTHREAD_MAX; i++) {
        if (ml_threads[i].used && ml_threads[i].tid == me) {
            slot = i;
            break;
        }
    }
    ml_spin_unlock(&ml_threads_lock);
    if (slot >= 0) ml_run_slot(slot);
    {
        long code = 0;
        __ml_raw6(LX_SYS_exit, code, 0, 0, 0, 0, 0);
        for (;;) {
        }
    }
}


#endif /* LIBC_PTHREAD_THREAD_CORE_H */
