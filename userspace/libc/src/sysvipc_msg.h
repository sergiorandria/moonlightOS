/*
 * sysvipc_msg.h - message queue tables, msgget and msgsnd.
 *
 * Verbatim split from sysvipc.c; included only by sysvipc.c in the libc
 * single-TU build. Not standalone: shares the IPC table lock, id
 * sequence and permission helpers defined in earlier unity headers.
 */
#ifndef LIBC_SYSVIPC_MSG_H
#define LIBC_SYSVIPC_MSG_H

/* ================= message queues ================= */

typedef struct ml_msg {
    long type;
    size_t len;
    struct ml_msg *next;
    char data[];
} ml_msg_t;

typedef struct {
    int used;
    int seq;
    key_t key;
    struct ipc_perm perm;
    size_t qbytes;
    ml_msg_t *head, *tail;
    size_t qnum;
    size_t curbytes;
    pid_t lspid, lrpid;
    time_t stime, rtime, ctime;
    pthread_cond_t cond;
} ml_msq_t;

static ml_msq_t ml_msqs[ML_IPC_MAX];

static ml_msq_t *ml_msq_lookup(int id) {
    int i = id & 0xFF;
    if (i < 0 || i >= ML_IPC_MAX) return 0;
    if (!ml_msqs[i].used || ml_msqs[i].seq != (id >> 8)) return 0;
    return &ml_msqs[i];
}

static int ml_perm_ok(struct ipc_perm *p, int want) {
    uid_t me = getuid();
    gid_t mg = getgid();
    unsigned bits;
    if (me == 0) return 1;
    if (me == p->uid || me == p->cuid) bits = (p->mode >> 6) & 7;
    else if (mg == p->gid || mg == p->cgid) bits = (p->mode >> 3) & 7;
    else bits = p->mode & 7;
    return (bits & (unsigned)want) == (unsigned)want;
}

int msgget(key_t key, int flags) {
    int i, slot = -1;
    pthread_mutex_lock(&ml_ipc_mtx);
    for (i = 0; i < ML_IPC_MAX; i++) {
        if (!ml_msqs[i].used) {
            if (slot < 0) slot = i;
            continue;
        }
        if (key != IPC_PRIVATE && ml_msqs[i].key == key) {
            int id = ml_msqs[i].seq << 8 | i;
            if ((flags & IPC_CREAT) && (flags & IPC_EXCL)) {
                pthread_mutex_unlock(&ml_ipc_mtx);
                errno = EEXIST;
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
    if (slot < 0) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = ENOSPC;
        return -1;
    }
    {
        ml_msq_t *q = &ml_msqs[slot];
        memset(q, 0, sizeof(*q));
        q->used = 1;
        q->seq = ml_ipc_seq++;
        if (ml_ipc_seq <= 0) ml_ipc_seq = 1;
        q->key = key;
        q->perm.__key = key;
        q->perm.uid = q->perm.cuid = getuid();
        q->perm.gid = q->perm.cgid = getgid();
        q->perm.mode = (unsigned short)(flags & 0777);
        q->qbytes = 16384;
        q->ctime = q->stime = q->rtime = time(0);
        pthread_cond_init(&q->cond, 0);
        pthread_mutex_unlock(&ml_ipc_mtx);
        return q->seq << 8 | slot;
    }
}

int msgsnd(int id, const void *msgp, size_t size, int flags) {
    const struct msgbuf *m = msgp;
    ml_msg_t *node;
    ml_msq_t *q;
    if (!msgp || size > 8192) {
        errno = EINVAL;
        return -1;
    }
    if (m->mtype < 1) {
        errno = EINVAL;
        return -1;
    }
    pthread_mutex_lock(&ml_ipc_mtx);
    q = ml_msq_lookup(id);
    if (!q) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = EINVAL;
        return -1;
    }
    if (!ml_perm_ok(&q->perm, 2)) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = EACCES;
        return -1;
    }
    while (q->curbytes + size > q->qbytes) {
        if (flags & IPC_NOWAIT) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = EAGAIN;
            return -1;
        }
        pthread_cond_wait(&q->cond, &ml_ipc_mtx);
        q = ml_msq_lookup(id);
        if (!q) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = EIDRM;
            return -1;
        }
    }
    node = malloc(sizeof(*node) + size);
    if (!node) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = ENOMEM;
        return -1;
    }
    node->type = m->mtype;
    node->len = size;
    node->next = 0;
    memcpy(node->data, m->mtext, size);
    if (q->tail) q->tail->next = node;
    else q->head = node;
    q->tail = node;
    q->qnum++;
    q->curbytes += size;
    q->lspid = getpid();
    q->stime = time(0);
    pthread_cond_broadcast(&q->cond);
    pthread_mutex_unlock(&ml_ipc_mtx);
    return 0;
}

#endif /* LIBC_SYSVIPC_MSG_H */
