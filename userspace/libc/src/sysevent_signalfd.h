/*
 * sysevent_signalfd.h - signalfd queue and read operations.
 *
 * Verbatim split from sysevent.c; included only by sysevent.c in the libc
 * single-TU build. Not standalone: shares managed-fd table helpers and
 * lock functions defined in earlier unity headers.
 */
#ifndef LIBC_SYSEVENT_SIGNALFD_H
#define LIBC_SYSEVENT_SIGNALFD_H

/* ================= signalfd ================= */

static void ml_sfd_push(int sig) {
    int i;
    /* Called from raise()/poll paths with a blocked signal pending. */
    ml_mfd_lock_fn();
    for (i = 0; i < ML_MANAGED_MAX; i++) {
        ml_mfd_t *e = &ml_mfds[i];
        struct signalfd_siginfo si;
        unsigned char *nb;
        if (!e->used || e->kind != ML_FD_SIGNAL) continue;
        if (!(e->u.sg.mask & (1u << (sig - 1)))) continue;
        memset(&si, 0, sizeof(si));
        si.ssi_signo = (uint32_t)sig;
        si.ssi_pid = (uint32_t)getpid();
        si.ssi_uid = (uint32_t)getuid();
        if (e->u.sg.plen + sizeof(si) > 65536) continue; /* drop on flood */
        if (e->u.sg.plen + sizeof(si) > e->u.sg.pcap) {
            size_t nc = e->u.sg.pcap ? e->u.sg.pcap * 2 : 512;
            nb = realloc(e->u.sg.pending, nc);
            if (!nb) continue;
            e->u.sg.pending = nb;
            e->u.sg.pcap = nc;
        }
        memcpy(e->u.sg.pending + e->u.sg.plen, &si, sizeof(si));
        e->u.sg.plen += sizeof(si);
    }
    ml_mfd_unlock_fn();
}

int signalfd(int fd, const sigset_t *mask, int flags) {
    ml_mfd_t *e;
    static int hooked = 0;
    if (!mask) {
        errno = EINVAL;
        return -1;
    }
    if (flags & ~(SFD_CLOEXEC | SFD_NONBLOCK)) {
        errno = EINVAL;
        return -1;
    }
    if (!hooked) {
        __ml_sfd_register(ml_sfd_push);
        hooked = 1;
    }
    if (fd >= 0) {
        e = ml_mfd_find(fd);
        if (!e || e->kind != ML_FD_SIGNAL) {
            errno = EINVAL;
            return -1;
        }
        pthread_mutex_lock(&e->mtx);
        e->u.sg.mask = *mask;
        pthread_mutex_unlock(&e->mtx);
        return fd;
    }
    e = ml_mfd_alloc(ML_FD_SIGNAL);
    if (!e) return -1;
    e->u.sg.mask = *mask;
    if (flags & SFD_NONBLOCK) e->flags |= O_NONBLOCK;
    if (flags & SFD_CLOEXEC) e->flags |= O_CLOEXEC;
    return e->fd;
}

static ssize_t ml_signal_read(ml_mfd_t *e, void *buf, size_t n) {
    size_t unit = sizeof(struct signalfd_siginfo);
    if (n < unit) {
        errno = EINVAL;
        return -1;
    }
    for (;;) {
        size_t take = 0;
        pthread_mutex_lock(&e->mtx);
        if (e->u.sg.roff < e->u.sg.plen) {
            /* Whole structs only. */
            take = e->u.sg.plen - e->u.sg.roff;
            take -= take % unit;
            if (take > n) take = n - (n % unit);
            memcpy(buf, e->u.sg.pending + e->u.sg.roff, take);
            e->u.sg.roff += take;
            if (e->u.sg.roff == e->u.sg.plen) {
                e->u.sg.roff = e->u.sg.plen = 0;
            }
        }
        pthread_mutex_unlock(&e->mtx);
        if (take > 0) return (ssize_t)take;
        if (ml_nonblock(e)) {
            errno = EAGAIN;
            return -1;
        }
        {
            struct timespec sl = {0, 2000000L};
            nanosleep(&sl, 0);
        }
    }
}


#endif /* LIBC_SYSEVENT_SIGNALFD_H */
