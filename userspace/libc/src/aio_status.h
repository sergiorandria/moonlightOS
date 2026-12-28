/*
 * aio_status.h - error, return and cancellation reporting.
 *
 * Verbatim split from aio.c; included only by aio.c in the libc
 * single-TU build. Not standalone: shares queue, workers and
 * submission helpers defined in earlier unity headers.
 */
#ifndef LIBC_AIO_STATUS_H
#define LIBC_AIO_STATUS_H

int aio_error(const struct aiocb *cb) {
    if (!cb) {
        errno = EINVAL;
        return EINVAL;
    }
    if (!cb->__ml_done && cb->__ml_queued) return EINPROGRESS;
    return cb->__ml_err;
}

ssize_t aio_return(struct aiocb *cb) {
    if (!cb) {
        errno = EINVAL;
        return -1;
    }
    if (!cb->__ml_done) {
        errno = EINPROGRESS;
        return -1;
    }
    cb->__ml_queued = 0;
    errno = cb->__ml_err;
    return cb->__ml_ret;
}

int aio_cancel(int fd, struct aiocb *cb) {
    int i, found = 0, running = 0;
    pthread_mutex_lock(&ml_aio_mtx);
    for (i = 0; i < ml_aio_qn; i++) {
        struct aiocb *c = ml_aio_q[i];
        if (c->aio_fildes != fd) continue;
        if (cb && c != cb) continue;
        c->__ml_queued = 0;
        c->__ml_done = 1;
        c->__ml_err = ECANCELED;
        c->__ml_ret = -1;
        found = 1;
        {
            int j;
            for (j = i + 1; j < ml_aio_qn; j++) ml_aio_q[j - 1] = ml_aio_q[j];
            ml_aio_qn--;
            i--;
        }
    }
    pthread_mutex_unlock(&ml_aio_mtx);
    (void)running;
    if (!found) {
        /* Not queued: either running or unknown. */
        if (cb && cb->__ml_queued && !cb->__ml_done) return AIO_NOTCANCELED;
        return AIO_ALLDONE;
    }
    pthread_cond_broadcast(&ml_aio_cond);
    return AIO_CANCELED;
}

#endif /* LIBC_AIO_STATUS_H */
