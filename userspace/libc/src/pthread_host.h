/*
 * pthread_host.h - host-sim dlsym bindings and shared forward declarations.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_HOST_H
#define LIBC_PTHREAD_HOST_H

#ifndef __riscv
/* Host bindings: same signatures as our declarations, so the table
 * logic below runs unchanged against host threads. The libc originals
 * are resolved with dlsym(RTLD_NEXT): a plain asm alias cannot work
 * because our own pthread_* definitions interpose the host symbols at
 * static link (the alias would call back into us -> unbounded
 * recursion). dlsym itself needs no alias trick (we define nothing
 * named dlsym) and lives in libc on glibc >= 2.34. */
extern void *dlsym(void *handle, const char *sym) __asm__("dlsym");

typedef int (*ml_h_create_fn)(unsigned long *, const void *,
                              void *(*)(void *), void *);
typedef int (*ml_h_join_fn)(unsigned long, void **);
typedef int (*ml_h_detach_fn)(unsigned long);
typedef unsigned long (*ml_h_self_fn)(void);
typedef void (*ml_h_exit_fn)(void *);
typedef int (*ml_h_cancel_fn)(unsigned long);
typedef int (*ml_h_kill_fn)(unsigned long, int);

static struct {
    ml_h_create_fn create;
    ml_h_join_fn join;
    ml_h_detach_fn detach;
    ml_h_self_fn self;
    ml_h_exit_fn texit;
    ml_h_cancel_fn cancel;
    ml_h_kill_fn kill;
} ml_host;

static void ml_host_init(void) {
    static int done = 0;
    void *next;
    if (done) return;
    done = 1;
    next = (void *)-1L; /* RTLD_NEXT */
    ml_host.create = (ml_h_create_fn)dlsym(next, "pthread_create");
    ml_host.join = (ml_h_join_fn)dlsym(next, "pthread_join");
    ml_host.detach = (ml_h_detach_fn)dlsym(next, "pthread_detach");
    ml_host.self = (ml_h_self_fn)dlsym(next, "pthread_self");
    ml_host.texit = (ml_h_exit_fn)dlsym(next, "pthread_exit");
    ml_host.cancel = (ml_h_cancel_fn)dlsym(next, "pthread_cancel");
    ml_host.kill = (ml_h_kill_fn)dlsym(next, "pthread_kill");
}

static int __host_pthread_create(unsigned long *t, const void *a,
                                 void *(*fn)(void *), void *arg) {
    ml_host_init();
    return ml_host.create(t, a, fn, arg);
}

static int __host_pthread_join(unsigned long t, void **r) {
    ml_host_init();
    return ml_host.join(t, r);
}

static int __host_pthread_detach(unsigned long t) {
    ml_host_init();
    return ml_host.detach(t);
}

static unsigned long __host_pthread_self(void) {
    ml_host_init();
    return ml_host.self();
}

__attribute__((noreturn)) static void __host_pthread_exit(void *r) {
    ml_host_init();
    ml_host.texit(r);
    for (;;) {
    }
}

static int __host_pthread_cancel(unsigned long t) {
    ml_host_init();
    return ml_host.cancel(t);
}

static int __host_pthread_kill(unsigned long t, int sig) {
    ml_host_init();
    return ml_host.kill(t, sig);
}
#endif

long __ml_ret(long r);

/* R3.3: errno cell release on thread exit (errno.c). */
void __ml_errno_forget(void);


#endif /* LIBC_PTHREAD_HOST_H */
