/*
 * sysevent_core.h - managed-fd table, lookup and allocation.
 *
 * Verbatim split from sysevent.c; included only by sysevent.c in the libc
 * single-TU build. Not standalone: shares managed-fd table helpers and
 * lock functions defined in earlier unity headers.
 */
#ifndef LIBC_SYSEVENT_CORE_H
#define LIBC_SYSEVENT_CORE_H

typedef enum { ML_FD_EVENT, ML_FD_TIMER, ML_FD_SIGNAL, ML_FD_INOTIFY } ml_fd_kind_t;

typedef struct ml_watch ml_watch_t;

#define ML_MANAGED_MAX 32

typedef struct {
    int used;
    int fd;
    ml_fd_kind_t kind;
    int flags; /* O_NONBLOCK, O_CLOEXEC */
    pthread_mutex_t mtx;
    union {
        struct {
            uint64_t count;
            int sem;
        } ev;
        struct {
            int clockid;
            struct itimerspec spec;
            pthread_t thread;
            int armed;
            int started;
            int joined;
            int stop;
            long long arm_ns;
            uint64_t expirations;
        } tm;
        struct {
            sigset_t mask;
            unsigned char *pending;
            size_t plen, pcap;
            size_t roff;
        } sg;
        struct {
            struct ml_watch *watches;
            int next_wd;
            unsigned char *pending;
            size_t plen, pcap;
            size_t roff;
        } ino;
    } u;
} ml_mfd_t;

static ml_mfd_t ml_mfds[ML_MANAGED_MAX];
static int ml_mfd_lock = 0;
static int ml_mfd_next = ML_FD_BASE;

static void ml_mfd_lock_fn(void) {
    while (__sync_lock_test_and_set(&ml_mfd_lock, 1)) {
    }
}

static void ml_mfd_unlock_fn(void) { __sync_lock_release(&ml_mfd_lock); }

static ml_mfd_t *ml_mfd_find(int fd) {
    int i;
    for (i = 0; i < ML_MANAGED_MAX; i++)
        if (ml_mfds[i].used && ml_mfds[i].fd == fd) return &ml_mfds[i];
    return 0;
}

static ml_mfd_t *ml_mfd_alloc(ml_fd_kind_t kind) {
    int i;
    ml_mfd_lock_fn();
    for (i = 0; i < ML_MANAGED_MAX; i++) {
        if (!ml_mfds[i].used) {
            memset(&ml_mfds[i], 0, sizeof(ml_mfds[i]));
            ml_mfds[i].used = 1;
            ml_mfds[i].fd = ml_mfd_next++;
            ml_mfds[i].kind = kind;
            pthread_mutex_init(&ml_mfds[i].mtx, 0);
            ml_mfd_unlock_fn();
            return &ml_mfds[i];
        }
    }
    ml_mfd_unlock_fn();
    errno = EMFILE;
    return 0;
}

static int ml_nonblock(ml_mfd_t *e) { return (e->flags & O_NONBLOCK) != 0; }


#endif /* LIBC_SYSEVENT_CORE_H */
