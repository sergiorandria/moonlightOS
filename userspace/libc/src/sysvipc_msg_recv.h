/*
 * sysvipc_msg_recv.h - message receive and queue control operations.
 *
 * Verbatim split from sysvipc.c; included only by sysvipc.c in the libc
 * single-TU build. Not standalone: shares the IPC table lock, id
 * sequence and permission helpers defined in earlier unity headers.
 */
#ifndef LIBC_SYSVIPC_MSG_RECV_H
#define LIBC_SYSVIPC_MSG_RECV_H

ssize_t msgrcv(int id, void *msgp, size_t size, long type, int flags) {
    struct msgbuf *m = msgp;
    ml_msq_t *q;
    ml_msg_t *prev, *node;
    if (!msgp) {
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
    if (!ml_perm_ok(&q->perm, 4)) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        errno = EACCES;
        return -1;
    }
    for (;;) {
        prev = 0;
        node = q->head;
        if (type == 0) {
            /* first message */
        } else if (type > 0) {
            if (flags & MSG_EXCEPT) {
                while (node && node->type == type) {
                    prev = node;
                    node = node->next;
                }
            } else {
                while (node && node->type != type) {
                    prev = node;
                    node = node->next;
                }
            }
        } else {
            /* lowest type <= -type */
            ml_msg_t *best = 0, *bestprev = 0;
            long want = -type;
            prev = 0;
            node = q->head;
            while (node) {
                if (node->type <= want &&
                    (!best || node->type < best->type)) {
                    best = node;
                    bestprev = prev;
                }
                prev = node;
                node = node->next;
            }
            node = best;
            prev = bestprev;
        }
        if (node) break;
        if (flags & IPC_NOWAIT) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = ENOMSG;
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
    if (node->len > size) {
        if (!(flags & MSG_NOERROR)) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = E2BIG;
            return -1;
        }
    }
    {
        size_t n = node->len > size ? size : node->len;
        ssize_t ret = (ssize_t)node->len;
        m->mtype = node->type;
        memcpy(m->mtext, node->data, n);
        if (prev) prev->next = node->next;
        else q->head = node->next;
        if (q->tail == node) q->tail = prev;
        q->qnum--;
        q->curbytes -= node->len;
        q->lrpid = getpid();
        q->rtime = time(0);
        free(node);
        pthread_cond_broadcast(&q->cond);
        pthread_mutex_unlock(&ml_ipc_mtx);
        return ret;
    }
}

int msgctl(int id, int cmd, struct msqid_ds *buf) {
    ml_msq_t *q;
    pthread_mutex_lock(&ml_ipc_mtx);
    if (cmd == IPC_RMID) {
        ml_msg_t *n;
        q = ml_msq_lookup(id);
        if (!q) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = EINVAL;
            return -1;
        }
        n = q->head;
        while (n) {
            ml_msg_t *t = n->next;
            free(n);
            n = t;
        }
        memset(q, 0, sizeof(*q));
        pthread_mutex_unlock(&ml_ipc_mtx);
        return 0;
    }
    q = ml_msq_lookup(id);
    if (!q) {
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
        buf->msg_perm = q->perm;
        buf->msg_qnum = q->qnum;
        buf->msg_qbytes = q->qbytes;
        buf->msg_lspid = q->lspid;
        buf->msg_lrpid = q->lrpid;
        buf->msg_stime = q->stime;
        buf->msg_rtime = q->rtime;
        buf->msg_ctime = q->ctime;
        pthread_mutex_unlock(&ml_ipc_mtx);
        return 0;
    }
    if (cmd == IPC_SET) {
        if (!buf) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            errno = EFAULT;
            return -1;
        }
        q->perm.uid = buf->msg_perm.uid;
        q->perm.gid = buf->msg_perm.gid;
        q->perm.mode = buf->msg_perm.mode & 0777;
        if (buf->msg_qbytes) q->qbytes = buf->msg_qbytes;
        q->ctime = time(0);
        pthread_mutex_unlock(&ml_ipc_mtx);
        return 0;
    }
    pthread_mutex_unlock(&ml_ipc_mtx);
    errno = EINVAL;
    return -1;
}

#endif /* LIBC_SYSVIPC_MSG_RECV_H */
