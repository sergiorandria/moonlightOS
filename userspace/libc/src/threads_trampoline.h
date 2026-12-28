/*
 * threads_trampoline.h - heap start pack and pthread entry trampoline.
 *
 * Verbatim split from threads.c; included only by threads.c in the
 * libc single-TU build. Not standalone: shares C11 thread types and
 * trampoline state defined in earlier unity headers.
 */
#ifndef LIBC_THREADS_TRAMPOLINE_H
#define LIBC_THREADS_TRAMPOLINE_H

typedef struct {
    thrd_start_t fn;
    void *arg;
    int code;
    int done;
} ml_thrd_pack_t;

static void *ml_thrd_entry(void *v) {
    ml_thrd_pack_t *p = v;
    int rc = p->fn(p->arg);
    p->code = rc;
    p->done = 1;
    return (void *)(intptr_t)rc;
}

#endif /* LIBC_THREADS_TRAMPOLINE_H */
