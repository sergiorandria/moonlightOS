/*
 * aio_workers.h - completion firing, worker pool and lazy pool start.
 *
 * Verbatim split from aio.c; included only by aio.c in the libc
 * single-TU build. Not standalone: shares queue, workers and
 * submission helpers defined in earlier unity headers.
 */
#ifndef LIBC_AIO_WORKERS_H
#define LIBC_AIO_WORKERS_H

static void ml_aio_fire(struct aiocb *cb) {
    if (cb->aio_sigevent.sigev_notify == SIGEV_THREAD &&
        cb->aio_sigevent.sigev_notify_function) {
        /* Detached notifier thread runs the callback. */
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        /* Deliberate: the sigval callback is adapted to a thread start
         * routine by bit-preserving cast through uintptr_t. */
        if (pthread_create(&t, &a,
                           (void *(*)(void *))(uintptr_t)cb->aio_sigevent.sigev_notify_function,
                           cb->aio_sigevent.sigev_value.sival_ptr) != 0) {
            /* Thread birth failed: run inline (still delivers). */
            cb->aio_sigevent.sigev_notify_function(
                cb->aio_sigevent.sigev_value);
        }
        pthread_attr_destroy(&a);
    } else if (cb->aio_sigevent.sigev_notify == SIGEV_SIGNAL) {
        raise(cb->aio_sigevent.sigev_signo);
    }
}

static void *ml_aio_worker(void *arg) {
    (void)arg;
    for (;;) {
        struct aiocb *cb = 0;
        int i;
        pthread_mutex_lock(&ml_aio_mtx);
        while (ml_aio_qn == 0)
            pthread_cond_wait(&ml_aio_cond, &ml_aio_mtx);
        cb = ml_aio_q[0];
        for (i = 1; i < ml_aio_qn; i++) ml_aio_q[i - 1] = ml_aio_q[i];
        ml_aio_qn--;
        pthread_mutex_unlock(&ml_aio_mtx);
        if (cb->aio_lio_opcode == LIO_READ)
            cb->__ml_ret =
                pread(cb->aio_fildes, cb->aio_buf, cb->aio_nbytes,
                      cb->aio_offset);
        else if (cb->aio_lio_opcode == LIO_WRITE)
            cb->__ml_ret =
                pwrite(cb->aio_fildes, cb->aio_buf, cb->aio_nbytes,
                       cb->aio_offset);
        else
            cb->__ml_ret = fsync(cb->aio_fildes) == 0 ? 0 : -1;
        cb->__ml_err = cb->__ml_ret < 0 ? errno : 0;
        cb->__ml_done = 1;
        pthread_cond_broadcast(&ml_aio_cond);
        ml_aio_fire(cb);
    }
    return 0;
}

static int ml_aio_ensure(void) {
    int i;
    if (ml_aio_started) return 0;
    for (i = 0; i < ML_AIO_WORKERS; i++) {
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&t, &a, ml_aio_worker, 0) != 0) {
            pthread_attr_destroy(&a);
            return -1;
        }
        pthread_attr_destroy(&a);
    }
    ml_aio_started = 1;
    return 0;
}

#endif /* LIBC_AIO_WORKERS_H */
