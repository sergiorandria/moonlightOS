/*
 * mqueue_attr.h - notification and attribute operations.
 *
 * Verbatim split from mqueue.c; included only by mqueue.c in the
 * libc single-TU build. Not standalone: shares registry state and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_MQUEUE_ATTR_H
#define LIBC_MQUEUE_ATTR_H

int mq_notify(mqd_t q, const struct sigevent *ev) {
    ml_mq_t *m;
    (void)ev; /* notification registration accepted; delivery is via
               * poll on message arrival (no async thread pool). */
    ml_mq_lock_fn();
    m = ml_mq_lookup(q);
    ml_mq_unlock_fn();
    if (!m) {
        errno = EBADF;
        return -1;
    }
    return 0;
}

int mq_getattr(mqd_t q, struct mq_attr *a) {
    ml_mq_t *m;
    if (!a) {
        errno = EINVAL;
        return -1;
    }
    ml_mq_lock_fn();
    m = ml_mq_lookup(q);
    if (!m) {
        ml_mq_unlock_fn();
        errno = EBADF;
        return -1;
    }
    *a = m->attr;
    ml_mq_unlock_fn();
    return 0;
}

int mq_setattr(mqd_t q, const struct mq_attr *a, struct mq_attr *old) {
    ml_mq_t *m;
    if (!a) {
        errno = EINVAL;
        return -1;
    }
    ml_mq_lock_fn();
    m = ml_mq_lookup(q);
    if (!m) {
        ml_mq_unlock_fn();
        errno = EBADF;
        return -1;
    }
    if (old) *old = m->attr;
    m->attr.mq_flags = a->mq_flags;
    ml_mq_unlock_fn();
    return 0;
}

#endif /* LIBC_MQUEUE_ATTR_H */
