/*
 * pthread_attr.h - thread attribute getters and setters.
 *
 * Verbatim split from pthread.c; included only by pthread.c in the libc
 * single-TU build. Not standalone: shares thread-table, spinlock and
 * host-binding helpers defined in earlier unity headers.
 */
#ifndef LIBC_PTHREAD_ATTR_H
#define LIBC_PTHREAD_ATTR_H

/* ---- attributes ---- */

int pthread_attr_init(pthread_attr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    a->stacksize = ML_PTHREAD_STACK;
    a->guardsize = 4096;
    a->detached = 0;
    a->scope = PTHREAD_SCOPE_SYSTEM;
    a->inherit = PTHREAD_INHERIT_SCHED;
    a->policy = 0;
    a->stackaddr = 0;
    return 0;
}

int pthread_attr_destroy(pthread_attr_t *a) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    return 0;
}

int pthread_attr_setdetachstate(pthread_attr_t *a, int s) {
    if (!a || (s != 0 && s != 1)) {
        errno = EINVAL;
        return EINVAL;
    }
    a->detached = s;
    return 0;
}

int pthread_attr_getdetachstate(const pthread_attr_t *a, int *s) {
    if (!a || !s) {
        errno = EINVAL;
        return EINVAL;
    }
    *s = a->detached;
    return 0;
}

int pthread_attr_setstacksize(pthread_attr_t *a, size_t n) {
    if (!a || n < 8192) {
        errno = EINVAL;
        return EINVAL;
    }
    a->stacksize = n;
    return 0;
}

int pthread_attr_getstacksize(const pthread_attr_t *a, size_t *n) {
    if (!a || !n) {
        errno = EINVAL;
        return EINVAL;
    }
    *n = a->stacksize;
    return 0;
}

int pthread_attr_setstack(pthread_attr_t *a, void *addr, size_t n) {
    if (!a || !addr || n < 8192) {
        errno = EINVAL;
        return EINVAL;
    }
    a->stackaddr = addr;
    a->stacksize = n;
    return 0;
}

int pthread_attr_getstack(const pthread_attr_t *a, void **addr,
                          size_t *n) {
    if (!a || !addr || !n) {
        errno = EINVAL;
        return EINVAL;
    }
    *addr = a->stackaddr;
    *n = a->stacksize;
    return 0;
}

int pthread_attr_setguardsize(pthread_attr_t *a, size_t n) {
    if (!a) {
        errno = EINVAL;
        return EINVAL;
    }
    a->guardsize = n;
    return 0;
}

int pthread_attr_getguardsize(const pthread_attr_t *a, size_t *n) {
    if (!a || !n) {
        errno = EINVAL;
        return EINVAL;
    }
    *n = a->guardsize;
    return 0;
}


#endif /* LIBC_PTHREAD_ATTR_H */
