/*
 * mqueue_send.h - priority send and blocking send.
 *
 * Verbatim split from mqueue.c; included only by mqueue.c in the
 * libc single-TU build. Not standalone: shares registry state and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_MQUEUE_SEND_H
#define LIBC_MQUEUE_SEND_H

static int ml_mq_send_locked(ml_mq_t *m, const char *msg, unsigned n,
                             unsigned prio) {
    unsigned pos, k;
    if (m->count >= (unsigned)m->attr.mq_maxmsg) {
        errno = EAGAIN;
        return -1;
    }
    if (n > (unsigned)m->attr.mq_msgsize) {
        errno = EMSGSIZE;
        return -1;
    }
    /* Priority insertion: higher prio nearer the head. */
    pos = m->tail;
    for (k = 0; k < m->count; k++) {
        unsigned idx = (m->head + k) % ML_MQ_MSGS;
        if (m->prios[idx] < prio) break;
        pos = idx;
    }
    if (pos != m->tail) {
        unsigned cur = m->tail;
        while (cur != pos) {
            unsigned prev =
                (cur + ML_MQ_MSGS - 1) % ML_MQ_MSGS;
            memcpy(m->msgs[cur], m->msgs[prev], ML_MQ_SIZE);
            m->lens[cur] = m->lens[prev];
            m->prios[cur] = m->prios[prev];
            cur = prev;
        }
    }
    memcpy(m->msgs[pos], msg, n);
    m->lens[pos] = n;
    m->prios[pos] = prio;
    m->tail = (m->tail + 1) % ML_MQ_MSGS;
    m->count++;
    m->attr.mq_curmsgs = (long)m->count;
    return 0;
}

int mq_send(mqd_t q, const char *msg, unsigned n, unsigned prio) {
    int r;
    ml_mq_t *m;
    if (!msg) {
        errno = EFAULT;
        return -1;
    }
    ml_mq_lock_fn();
    m = ml_mq_lookup(q);
    if (!m) {
        ml_mq_unlock_fn();
        errno = EBADF;
        return -1;
    }
    r = ml_mq_send_locked(m, msg, n, prio);
    ml_mq_unlock_fn();
    if (r != 0 && errno == EAGAIN) {
        /* Blocking send: wait for room. */
        for (;;) {
            sched_yield();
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
        }
    }
    return r;
}

#endif /* LIBC_MQUEUE_SEND_H */
