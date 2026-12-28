/*
 * aio_submit.h - submission validation, queueing and read, write and fsync entry points.
 *
 * Verbatim split from aio.c; included only by aio.c in the libc
 * single-TU build. Not standalone: shares queue, workers and
 * submission helpers defined in earlier unity headers.
 */
#ifndef LIBC_AIO_SUBMIT_H
#define LIBC_AIO_SUBMIT_H

static int ml_aio_submit(struct aiocb *cb, int op) {
    if (!cb || !cb->aio_buf || cb->aio_nbytes == 0) {
        errno = EINVAL;
        return -1;
    }
    cb->aio_lio_opcode = op;
    cb->__ml_err = EINPROGRESS;
    cb->__ml_ret = 0;
    cb->__ml_done = 0;
    cb->__ml_queued = 1;
    pthread_mutex_lock(&ml_aio_mtx);
    if (!ml_aio_started) {
        pthread_mutex_unlock(&ml_aio_mtx);
        if (ml_aio_ensure() != 0) return -1;
        pthread_mutex_lock(&ml_aio_mtx);
    }
    if (ml_aio_qn >= ML_AIO_DEPTH) {
        pthread_mutex_unlock(&ml_aio_mtx);
        errno = EAGAIN;
        return -1;
    }
    ml_aio_q[ml_aio_qn++] = cb;
    pthread_cond_signal(&ml_aio_cond);
    pthread_mutex_unlock(&ml_aio_mtx);
    return 0;
}

int aio_read(struct aiocb *cb) { return ml_aio_submit(cb, LIO_READ); }
int aio_write(struct aiocb *cb) { return ml_aio_submit(cb, LIO_WRITE); }

int aio_fsync(int op, struct aiocb *cb) {
    (void)op; /* O_SYNC/DATASYNC alike: the store is write-through. */
    return ml_aio_submit(cb, LIO_NOP);
}

#endif /* LIBC_AIO_SUBMIT_H */
