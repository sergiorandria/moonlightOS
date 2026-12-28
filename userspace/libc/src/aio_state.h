/*
 * aio_state.h - bounded queue, synchronization primitives and start flag.
 *
 * Verbatim split from aio.c; included only by aio.c in the libc
 * single-TU build. Not standalone: shares queue, workers and
 * submission helpers defined in earlier unity headers.
 */
#ifndef LIBC_AIO_STATE_H
#define LIBC_AIO_STATE_H

#define ML_AIO_DEPTH 64
#define ML_AIO_WORKERS 4

static struct aiocb *ml_aio_q[ML_AIO_DEPTH];
static int ml_aio_qn = 0;
static pthread_mutex_t ml_aio_mtx = {0, 0, 0, 0};
static pthread_cond_t ml_aio_cond = {0, 0, 0};
static int ml_aio_started = 0;

#endif /* LIBC_AIO_STATE_H */
