/*
 * sysvipc_sem_ctl.h - semaphore control operations.
 *
 * Verbatim split from sysvipc.c; included only by sysvipc.c in the libc
 * single-TU build. Not standalone: shares the IPC table lock, id
 * sequence and permission helpers defined in earlier unity headers.
 */
#ifndef LIBC_SYSVIPC_SEM_CTL_H
#define LIBC_SYSVIPC_SEM_CTL_H

int semctl(int id, int num, int cmd, ...) {
    ml_sem_t *s;
    va_list ap;
    int r = 0;
    va_start(ap, cmd);
    pthread_mutex_lock(&ml_ipc_mtx);
    if (cmd == IPC_RMID) {
        s = ml_sem_lookup(id);
        if (!s) {
            pthread_mutex_unlock(&ml_ipc_mtx);
            va_end(ap);
            errno = EINVAL;
            return -1;
        }
        free(s->vals);
        free(s->waits);
        free(s->zwaits);
        memset(s, 0, sizeof(*s));
        pthread_mutex_unlock(&ml_ipc_mtx);
        va_end(ap);
        return 0;
    }
    s = ml_sem_lookup(id);
    if (!s) {
        pthread_mutex_unlock(&ml_ipc_mtx);
        va_end(ap);
        errno = EINVAL;
        return -1;
    }
    switch (cmd) {
    case GETVAL: {
        if (num < 0 || num >= s->nsems) {
            errno = EINVAL;
            r = -1;
        } else r = s->vals[num];
        break;
    }
    case SETVAL: {
        int v = va_arg(ap, int);
        if (num < 0 || num >= s->nsems || v < 0 || v > 32767) {
            errno = EINVAL;
            r = -1;
        } else {
            s->vals[num] = (unsigned short)v;
            s->ctime = time(0);
            pthread_cond_broadcast(&s->cond);
        }
        break;
    }
    case GETALL: {
        unsigned short *a = va_arg(ap, unsigned short *);
        if (!a) {
            errno = EFAULT;
            r = -1;
        } else memcpy(a, s->vals, (size_t)s->nsems * sizeof(*a));
        break;
    }
    case SETALL: {
        unsigned short *a = va_arg(ap, unsigned short *);
        int i;
        if (!a) {
            errno = EFAULT;
            r = -1;
        } else {
            for (i = 0; i < s->nsems; i++) s->vals[i] = a[i];
            s->ctime = time(0);
            pthread_cond_broadcast(&s->cond);
        }
        break;
    }
    case IPC_STAT: {
        struct semid_ds *b = va_arg(ap, struct semid_ds *);
        if (!b) {
            errno = EFAULT;
            r = -1;
        } else {
            b->sem_perm = s->perm;
            b->array = s->vals;
            b->sem_nsems = (unsigned short)s->nsems;
            b->sem_otime = s->otime;
            b->sem_ctime = s->ctime;
        }
        break;
    }
    case IPC_SET: {
        struct semid_ds *b = va_arg(ap, struct semid_ds *);
        if (!b) {
            errno = EFAULT;
            r = -1;
        } else {
            s->perm.uid = b->sem_perm.uid;
            s->perm.gid = b->sem_perm.gid;
            s->perm.mode = b->sem_perm.mode & 0777;
            s->ctime = time(0);
        }
        break;
    }
    case GETPID:
    case GETNCNT:
    case GETZCNT:
        r = 0; /* no per-sem waiter accounting exposed; valid set */
        break;
    default:
        errno = EINVAL;
        r = -1;
        break;
    }
    pthread_mutex_unlock(&ml_ipc_mtx);
    va_end(ap);
    return r;
}

#endif /* LIBC_SYSVIPC_SEM_CTL_H */
