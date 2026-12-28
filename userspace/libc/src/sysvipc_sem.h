/*
 * sysvipc_sem.h - semaphore tables, semget and semop operations.
 *
 * Verbatim split from sysvipc.c; included only by sysvipc.c in the libc
 * single-TU build. Not standalone: shares the IPC table lock, id
 * sequence and permission helpers defined in earlier unity headers.
 */
#ifndef LIBC_SYSVIPC_SEM_H
#define LIBC_SYSVIPC_SEM_H

/* ================= semaphores ================= */

typedef struct {
    int used;
    int seq;
    key_t key;
    struct ipc_perm perm;
    int nsems;
    unsigned short *vals;
    int *waits;
    int *zwaits;
    time_t otime, ctime;
    pthread_cond_t cond;
    /* SEM_UNDO journal: per-thread adjustments applied at release. */
    struct {
        int tid;
        int semnum;
        int adj;
    } undo[64];
    int nundo;
} ml_sem_t;

static ml_sem_t ml_sems[ML_IPC_MAX];

static ml_sem_t *ml_sem_lookup(int id) {
    int i = id & 0xFF;
    if (i < 0 || i >= ML_IPC_MAX) return 0;
    if (!ml_sems[i].used || ml_sems[i].seq != (id >> 8)) return 0;
    return &ml_sems[i];
}

int semget(key_t key, int nsems, int flags) {
    int i, slot = -1;
    if (nsems < 0 || nsems > 256) {
        errno = EINVAL;
        return -1;
    }
    pthread_mutex_lock(&ml_ipc_mtx);
    for (i = 0; i < ML_IPC_MAX; i++) {
        if (!ml_sems[i].used) {
            if (slot < 0) slot = i;
            continue;
        }
        if (key != IPC_PRIVATE && ml_sems[i].key == key) {
            int id = ml_sems[i].seq << 8 | i;
            if ((flags & IPC_CREAT) && (flags & IPC_EXCL)) {
                pthread_mutex_unlock(&ml_ipc_mtx);
                errno = EEXIST;
                return -1;
            }
            if (nsems && nsems != ml_sems[i].nsems) {
                pthread_mutex_unlock(&ml_ipc_mtx);
                errno = EINVAL;
                return -1;
            }
            pthread_mutex_unlock(&ml_ipc_mtx);
            return id;
        }
    }
    if (key != IPC_PRIVATE && !(flags & IPC_CREAT)) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = ENOENT;
        return -1;
    }
    if (slot < 0 || nsems == 0) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = nsems == 0 ? EINVAL : ENOSPC;
        return -1;
    }
    {
        ml_sem_t *s = &ml_sems[slot];
        memset(s, 0, sizeof(*s));
        s->used = 1;
        s->seq = ml_ipc_seq++;
        if (ml_ipc_seq <= 0) ml_ipc_seq = 1;
        s->key = key;
        s->perm.__key = key;
        s->perm.uid = s->perm.cuid = getuid();
        s->perm.gid = s->perm.cgid = getgid();
        s->perm.mode = (unsigned short)(flags & 0777);
        s->nsems = nsems;
        s->vals = calloc((size_t)nsems, sizeof(unsigned short));
        s->waits = calloc((size_t)nsems, sizeof(int));
        s->zwaits = calloc((size_t)nsems, sizeof(int));
        if (!s->vals || !s->waits || !s->zwaits) {
            free(s->vals);
            free(s->waits);
            free(s->zwaits);
            memset(s, 0, sizeof(*s));
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = ENOMEM;
            return -1;
        }
        s->ctime = time(0);
        pthread_cond_init(&s->cond, 0);
        pthread_mutex_unlock(&ml_ipc_mtx);
        return s->seq << 8 | slot;
    }
}

/* Apply one P/V step; caller holds ml_ipc_mtx. Returns 1 if the whole
 * op vector can proceed (all-or-nothing check), else 0. */
static int ml_sem_can(ml_sem_t *s, struct sembuf *ops, size_t nops) {
    size_t i;
    for (i = 0; i < nops; i++) {
        int n = ops[i].sem_num, op = ops[i].sem_op;
        if (n < 0 || n >= s->nsems) return -2;
        if (op == 0) {
            if (s->vals[n] != 0) return 0;
        } else if (op < 0) {
            if ((int)s->vals[n] + op < 0) return 0;
        }
    }
    return 1;
}

static void ml_sem_undo_add(ml_sem_t *s, int tid, int n, int adj) {
    int i;
    for (i = 0; i < s->nundo; i++) {
        if (s->undo[i].tid == tid && s->undo[i].semnum == n) {
            s->undo[i].adj += adj;
            return;
        }
    }
    if (s->nundo < 64) {
        s->undo[s->nundo].tid = tid;
        s->undo[s->nundo].semnum = n;
        s->undo[s->nundo].adj = adj;
        s->nundo++;
    }
}

int semop(int id, struct sembuf *ops, size_t nops) {
    return semtimedop(id, ops, nops, 0);
}

int semtimedop(int id, struct sembuf *ops, size_t nops,
               const struct timespec *timeout) {
    ml_sem_t *s;
    size_t i;
    long long deadline = 0;
    int tid;
    if (!ops || nops == 0 || nops > 64) {
        errno = EINVAL;
        return -1;
    }
    if (timeout) {
        struct timespec now;
        if (timeout->tv_nsec < 0 || timeout->tv_nsec >= 1000000000L) {
            errno = EINVAL;
            return -1;
        }
        if (timeout->tv_sec < 0) {
            errno = EAGAIN;
            return -1;
        }
        clock_gettime(CLOCK_REALTIME, &now);
        deadline = (now.tv_sec + timeout->tv_sec) * 1000000000LL +
                   now.tv_nsec + timeout->tv_nsec;
    }
    tid = getpid();
    pthread_mutex_lock(&ml_ipc_mtx);
    s = ml_sem_lookup(id);
    if (!s) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = EINVAL;
        return -1;
    }
    if (!ml_perm_ok(&s->perm, 2 | 4)) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = EACCES;
        return -1;
    }
    for (;;) {
        int can = ml_sem_can(s, ops, nops);
        if (can == -2) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = EFBIG;
            return -1;
        }
        if (can) break;
        if (timeout) {
            struct timespec now, sl = {0, 1000000L};
            long long now_ns;
            clock_gettime(CLOCK_REALTIME, &now);
            now_ns = now.tv_sec * 1000000000LL + now.tv_nsec;
            pthread_mutex_unlock(&ml_ipc_mtx);
            if (now_ns >= deadline) {
                errno = EAGAIN;
                return -1;
            }
            nanosleep(&sl, 0);
            pthread_mutex_lock(&ml_ipc_mtx);
            s = ml_sem_lookup(id);
            if (!s) {
                pthread_mutex_unlock(&ml_ipc_mtx);
                errno = EIDRM;
                return -1;
            }
            continue;
        }
        pthread_cond_wait(&s->cond, &ml_ipc_mtx);
        s = ml_sem_lookup(id);
        if (!s) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = EIDRM;
            return -1;
        }
    }
    for (i = 0; i < nops; i++) {
        int n = ops[i].sem_num, op = ops[i].sem_op;
        if (op == 0) continue;
        s->vals[n] = (unsigned short)((int)s->vals[n] + op);
        if (ops[i].sem_flg & SEM_UNDO) ml_sem_undo_add(s, tid, n, -op);
    }
    s->otime = time(0);
    pthread_cond_broadcast(&s->cond);
    pthread_mutex_unlock(&ml_ipc_mtx);
    return 0;
}

#endif /* LIBC_SYSVIPC_SEM_H */
