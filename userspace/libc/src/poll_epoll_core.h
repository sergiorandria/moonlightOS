/*
 * poll_epoll_core.h - epoll table, locking, create and lookup.
 *
 * Verbatim split from poll.c; included only by poll.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers,
 * fd sets and epoll state defined in earlier unity headers.
 */
#ifndef LIBC_POLL_EPOLL_CORE_H
#define LIBC_POLL_EPOLL_CORE_H

/* ---- epoll: interest list in libc, readiness via poll ---- */

#define ML_EPOLL_MAX 16
typedef struct {
    int used;
    int flags;
    struct {
        int fd;
        unsigned events;
        epoll_data_t data;
    } items[FD_SETSIZE];
    unsigned n;
} ml_epoll_t;

static ml_epoll_t ml_eps[ML_EPOLL_MAX];
static int ml_ep_lock = 0;

static void ml_ep_lock_fn(void) {
    while (__sync_lock_test_and_set(&ml_ep_lock, 1)) sched_yield();
}

static void ml_ep_unlock_fn(void) {
    __sync_lock_release(&ml_ep_lock);
}

int epoll_create(int n) {
    (void)n;
    return epoll_create1(0);
}

int epoll_create1(int flags) {
    int i, pfd[2];
    if (flags & ~EPOLL_CLOEXEC) {
        errno = EINVAL;
        return -1;
    }
    if (pipe2(pfd, flags & EPOLL_CLOEXEC ? O_CLOEXEC : 0) != 0)
        return -1;
    /* The pipe's read end is the epoll fd (never written; the number
     * just needs to be a live fd). Stash the table slot in libc. */
    ml_ep_lock_fn();
    for (i = 0; i < ML_EPOLL_MAX; i++) {
        if (!ml_eps[i].used) {
            ml_eps[i].used = 1;
            ml_eps[i].flags = flags;
            ml_eps[i].n = 0;
            close(pfd[1]);
            ml_ep_unlock_fn();
            return pfd[0];
        }
    }
    ml_ep_unlock_fn();
    close(pfd[0]);
    close(pfd[1]);
    errno = ENOMEM;
    return -1;
}

static ml_epoll_t *ml_ep_find(int epfd, int *slot_out) {
    /* epfds are pipe read ends; find our table by scanning is
     * impossible from the number alone, so keep a parallel map. */
    static int ml_ep_fdmap[ML_EPOLL_MAX];
    static int ml_ep_init = 0;
    int i;
    if (!ml_ep_init) {
        for (i = 0; i < ML_EPOLL_MAX; i++) ml_ep_fdmap[i] = -1;
        ml_ep_init = 1;
    }
    for (i = 0; i < ML_EPOLL_MAX; i++) {
        if (ml_eps[i].used && ml_ep_fdmap[i] == epfd) {
            if (slot_out) *slot_out = i;
            return &ml_eps[i];
        }
    }
    /* First lookup after create: adopt the fd into the newest free
     * mapping. */
    for (i = 0; i < ML_EPOLL_MAX; i++) {
        if (ml_eps[i].used && ml_ep_fdmap[i] == -1) {
            ml_ep_fdmap[i] = epfd;
            if (slot_out) *slot_out = i;
            return &ml_eps[i];
        }
    }
    return 0;
}

#endif /* LIBC_POLL_EPOLL_CORE_H */
