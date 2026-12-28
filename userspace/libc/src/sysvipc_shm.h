/*
 * sysvipc_shm.h - shared memory segments and control operations.
 *
 * Verbatim split from sysvipc.c; included only by sysvipc.c in the libc
 * single-TU build. Not standalone: shares the IPC table lock, id
 * sequence and permission helpers defined in earlier unity headers.
 */
#ifndef LIBC_SYSVIPC_SHM_H
#define LIBC_SYSVIPC_SHM_H

/* ================= shared memory ================= */

typedef struct {
    int used;
    int seq;
    key_t key;
    struct ipc_perm perm;
    size_t size;
    void *addr;
    int nattch;
    pid_t cpid, lpid;
    time_t atime, dtime, ctime;
} ml_shm_t;

static ml_shm_t ml_shms[ML_IPC_MAX];

static ml_shm_t *ml_shm_lookup(int id) {
    int i = id & 0xFF;
    if (i < 0 || i >= ML_IPC_MAX) return 0;
    if (!ml_shms[i].used || ml_shms[i].seq != (id >> 8)) return 0;
    return &ml_shms[i];
}

int shmget(key_t key, size_t size, int flags) {
    int i, slot = -1;
    pthread_mutex_lock(&ml_ipc_mtx);
    for (i = 0; i < ML_IPC_MAX; i++) {
        if (!ml_shms[i].used) {
            if (slot < 0) slot = i;
            continue;
        }
        if (key != IPC_PRIVATE && ml_shms[i].key == key) {
            int id = ml_shms[i].seq << 8 | i;
            if ((flags & IPC_CREAT) && (flags & IPC_EXCL)) {
                pthread_mutex_unlock(&ml_ipc_mtx);
                errno = EEXIST;
                return -1;
            }
            if (size && size != ml_shms[i].size) {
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
    if (slot < 0 || size == 0 || size > (1u << 24)) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = size == 0 ? EINVAL : ENOSPC;
        return -1;
    }
    {
        ml_shm_t *s = &ml_shms[slot];
        void *mem;
        size_t rounded = (size + 4095) & ~(size_t)4095;
        pthread_mutex_unlock(&ml_ipc_mtx);
        mem = mmap(0, rounded, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mem == MAP_FAILED) return -1;
        memset(mem, 0, rounded);
        pthread_mutex_lock(&ml_ipc_mtx);
        memset(s, 0, sizeof(*s));
        s->used = 1;
        s->seq = ml_ipc_seq++;
        if (ml_ipc_seq <= 0) ml_ipc_seq = 1;
        s->key = key;
        s->perm.__key = key;
        s->perm.uid = s->perm.cuid = getuid();
        s->perm.gid = s->perm.cgid = getgid();
        s->perm.mode = (unsigned short)(flags & 0777);
        s->size = size;
        s->addr = mem;
        s->cpid = getpid();
        s->ctime = time(0);
        pthread_mutex_unlock(&ml_ipc_mtx);
        return s->seq << 8 | slot;
    }
}

void *shmat(int id, const void *addr, int flags) {
    ml_shm_t *s;
    (void)addr;
    (void)flags; /* single address space: attach = segment address */
    pthread_mutex_lock(&ml_ipc_mtx);
    s = ml_shm_lookup(id);
    if (!s) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = EINVAL;
        return (void *)-1;
    }
    if (!ml_perm_ok(&s->perm, (flags & SHM_RDONLY) ? 4 : 6)) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = EACCES;
        return (void *)-1;
    }
    s->nattch++;
    s->lpid = getpid();
    s->atime = time(0);
    pthread_mutex_unlock(&ml_ipc_mtx);
    return s->addr;
}

int shmdt(const void *addr) {
    int i;
    if (!addr) {
        errno = EINVAL;
        return -1;
    }
    pthread_mutex_lock(&ml_ipc_mtx);
    for (i = 0; i < ML_IPC_MAX; i++) {
        if (ml_shms[i].used && ml_shms[i].addr == addr) {
            ml_shms[i].nattch--;
            ml_shms[i].lpid = getpid();
            ml_shms[i].dtime = time(0);
            pthread_mutex_unlock(&ml_ipc_mtx);
            return 0;
        }
    }
    pthread_mutex_unlock(&ml_ipc_mtx);
    errno = EINVAL;
    return -1;
}

int shmctl(int id, int cmd, struct shmid_ds *buf) {
    ml_shm_t *s;
    pthread_mutex_lock(&ml_ipc_mtx);
    if (cmd == IPC_RMID) {
        s = ml_shm_lookup(id);
        if (!s) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = EINVAL;
            return -1;
        }
        munmap(s->addr, (s->size + 4095) & ~(size_t)4095);
        memset(s, 0, sizeof(*s));
        pthread_mutex_unlock(&ml_ipc_mtx);
        return 0;
    }
    s = ml_shm_lookup(id);
    if (!s) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = EINVAL;
        return -1;
    }
    if (cmd == IPC_STAT) {
        if (!buf) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = EFAULT;
            return -1;
        }
        buf->shm_perm = s->perm;
        buf->shm_segsz = s->size;
        buf->shm_lpid = s->lpid;
        buf->shm_cpid = s->cpid;
        buf->shm_nattch = (unsigned long)(s->nattch < 0 ? 0 : s->nattch);
        buf->shm_atime = s->atime;
        buf->shm_dtime = s->dtime;
        buf->shm_ctime = s->ctime;
        pthread_mutex_unlock(&ml_ipc_mtx);
        return 0;
    }
    if (cmd == IPC_SET) {
        if (!buf) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = EFAULT;
            return -1;
        }
        s->perm.uid = buf->shm_perm.uid;
        s->perm.gid = buf->shm_perm.gid;
        s->perm.mode = buf->shm_perm.mode & 0777;
        s->ctime = time(0);
        pthread_mutex_unlock(&ml_ipc_mtx);
        return 0;
    }
    if (cmd == SHM_LOCK || cmd == SHM_UNLOCK) {
        /* Always resident: locking is a successful no-op. */
        pthread_mutex_unlock(&ml_ipc_mtx);
        return 0;
    }
    pthread_mutex_unlock(&ml_ipc_mtx);
    errno = EINVAL;
    return -1;
}

#endif /* LIBC_SYSVIPC_SHM_H */
