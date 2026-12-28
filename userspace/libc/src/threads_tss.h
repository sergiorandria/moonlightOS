/*
 * threads_tss.h - thread-specific storage and call_once.
 *
 * Verbatim split from threads.c; included only by threads.c in the
 * libc single-TU build. Not standalone: shares C11 thread types and
 * trampoline state defined in earlier unity headers.
 */
#ifndef LIBC_THREADS_TSS_H
#define LIBC_THREADS_TSS_H

int tss_create(tss_t *k, tss_dtor_t dtor) {
    if (!k) return thrd_error;
    return pthread_key_create((pthread_key_t *)k,
                              (void (*)(void *))dtor) == 0
               ? thrd_success
               : thrd_error;
}

void tss_delete(tss_t k) { pthread_key_delete((pthread_key_t)k); }

int tss_set(tss_t k, void *v) {
    return pthread_setspecific((pthread_key_t)k, v) == 0 ? thrd_success
                                                         : thrd_error;
}

void *tss_get(tss_t k) { return pthread_getspecific((pthread_key_t)k); }

void call_once(once_flag *f, void (*fn)(void)) {
    pthread_once_t o;
    if (!f || !fn) return;
    /* Layout-compatible: both are {done, lock}. */
    memcpy(&o, f, sizeof(o));
    pthread_once(&o, fn);
    memcpy(f, &o, sizeof(*f));
}

#endif /* LIBC_THREADS_TSS_H */
