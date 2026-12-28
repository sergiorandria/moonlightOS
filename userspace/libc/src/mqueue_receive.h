/*
 * mqueue_receive.h - receive and timed send/receive operations.
 *
 * Verbatim split from mqueue.c; included only by mqueue.c in the
 * libc single-TU build. Not standalone: shares registry state and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_MQUEUE_RECEIVE_H
#define LIBC_MQUEUE_RECEIVE_H

int mq_receive(mqd_t q, char *msg, unsigned n, unsigned *prio) {
    ml_mq_t *m;
    if (!msg) {
        errno = EFAULT;
        return -1;
    }
    for (;;) {
        ml_mq_lock_fn();
        m = ml_mq_lookup(q);
        if (!m) {
            ml_mq_unlock_fn();
            errno = EBADF;
            return -1;
        }
        if (m->count > 0) {
            unsigned len = m->lens[m->head];
            if (n < len) {
                ml_mq_unlock_fn();
                errno = EMSGSIZE;
                return -1;
            }
            memcpy(msg, m->msgs[m->head], len);
            if (prio) *prio = m->prios[m->head];
            m->head = (m->head + 1) % ML_MQ_MSGS;
            m->count--;
            m->attr.mq_curmsgs = (long)m->count;
            ml_mq_unlock_fn();
            return (int)len;
        }
        ml_mq_unlock_fn();
        sched_yield();
    }
}

int mq_timedsend(mqd_t q, const char *msg, unsigned n, unsigned prio,
                 const struct timespec *ts) {
    long long deadline;
    struct timespec now;
    ml_mq_t *m;
    int r;
    if (!msg || !ts) {
        errno = EINVAL;
        return -1;
    }
    clock_gettime(CLOCK_REALTIME, &now);
    deadline = now.tv_sec * 1000000000LL + now.tv_nsec +
               ts->tv_sec * 1000000000LL + ts->tv_nsec;
    for (;;) {
        ml_mq_lock_fn();
        m = ml_mq_lookup(q);
        if (!m) {
            ml_mq_unlock_fn();
            errno = EBADF;
            return -1;
        }
        r = ml_mq_send_locked(m, msg, n, prio);
        ml_mq_unlock_fn();
        if (r == 0) return 0;
        if (errno != EAGAIN) return -1;
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec * 1000000000LL + now.tv_nsec >= deadline) {
            errno = ETIMEDOUT;
            return -1;
        }
        sched_yield();
    }
}

int mq_timedreceive(mqd_t q, char *msg, unsigned n, unsigned *prio,
                    const struct timespec *ts) {
    long long deadline;
    struct timespec now;
    if (!msg || !ts) {
        errno = EINVAL;
        return -1;
    }
    clock_gettime(CLOCK_REALTIME, &now);
    deadline = now.tv_sec * 1000000000LL + now.tv_nsec +
               ts->tv_sec * 1000000000LL + ts->tv_nsec;
    for (;;) {
        ml_mq_t *m;
        ml_mq_lock_fn();
        m = ml_mq_lookup(q);
        if (!m) {
            ml_mq_unlock_fn();
            errno = EBADF;
            return -1;
        }
        if (m->count > 0) {
            unsigned len = m->lens[m->head];
            if (n < len) {
                ml_mq_unlock_fn();
                errno = EMSGSIZE;
                return -1;
            }
            memcpy(msg, m->msgs[m->head], len);
            if (prio) *prio = m->prios[m->head];
            m->head = (m->head + 1) % ML_MQ_MSGS;
            m->count--;
            m->attr.mq_curmsgs = (long)m->count;
            ml_mq_unlock_fn();
            return (int)len;
        }
        ml_mq_unlock_fn();
        clock_gettime(CLOCK_REALTIME, &now);
        if (now.tv_sec * 1000000000LL + now.tv_nsec >= deadline) {
            errno = ETIMEDOUT;
            return -1;
        }
        sched_yield();
    }
}

#endif /* LIBC_MQUEUE_RECEIVE_H */
