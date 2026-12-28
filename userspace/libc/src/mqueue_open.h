/*
 * mqueue_open.h - open, close and unlink operations.
 *
 * Verbatim split from mqueue.c; included only by mqueue.c in the
 * libc single-TU build. Not standalone: shares registry state and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_MQUEUE_OPEN_H
#define LIBC_MQUEUE_OPEN_H

mqd_t mq_open(const char *name, int flags, ...) {
    int i;
    mode_t mode = 0666;
    struct mq_attr *attr = 0;
    if (!ml_mq_name_ok(name)) {
        errno = EINVAL;
        return -1;
    }
    if (flags & O_CREAT) {
        va_list ap;
        va_start(ap, flags);
        mode = (mode_t)va_arg(ap, int);
        attr = va_arg(ap, struct mq_attr *);
        va_end(ap);
        (void)mode;
    }
    ml_mq_lock_fn();
    for (i = 0; i < ML_MQ_MAX; i++) {
        if (ml_mqs[i].used && strcmp(ml_mqs[i].name, name) == 0) {
            if ((flags & (O_CREAT | O_EXCL)) == (O_CREAT | O_EXCL)) {
                ml_mq_unlock_fn();
                errno = EEXIST;
                return -1;
            }
            ml_mqs[i].refs++;
            ml_mq_unlock_fn();
            return ml_mq_id(&ml_mqs[i]);
        }
    }
    if (!(flags & O_CREAT)) {
        ml_mq_unlock_fn();
        errno = ENOENT;
        return -1;
    }
    for (i = 0; i < ML_MQ_MAX; i++) {
        if (!ml_mqs[i].used) {
            ml_mqs[i].used = 1;
            strncpy(ml_mqs[i].name, name, 31);
            ml_mqs[i].name[31] = '\0';
            ml_mqs[i].attr.mq_flags = 0;
            ml_mqs[i].attr.mq_maxmsg = ML_MQ_MSGS;
            ml_mqs[i].attr.mq_msgsize = ML_MQ_SIZE;
            ml_mqs[i].attr.mq_curmsgs = 0;
            if (attr) {
                if (attr->mq_maxmsg > 0 &&
                    attr->mq_maxmsg <= ML_MQ_MSGS)
                    ml_mqs[i].attr.mq_maxmsg = attr->mq_maxmsg;
                if (attr->mq_msgsize > 0 &&
                    attr->mq_msgsize <= ML_MQ_SIZE)
                    ml_mqs[i].attr.mq_msgsize = attr->mq_msgsize;
            }
            ml_mqs[i].head = ml_mqs[i].tail = ml_mqs[i].count = 0;
            ml_mqs[i].refs = 1;
            ml_mq_unlock_fn();
            return ml_mq_id(&ml_mqs[i]);
        }
    }
    ml_mq_unlock_fn();
    errno = ENOMEM;
    return -1;
}

int mq_close(mqd_t q) {
    ml_mq_t *m;
    ml_mq_lock_fn();
    m = ml_mq_lookup(q);
    if (!m) {
        ml_mq_unlock_fn();
        errno = EBADF;
        return -1;
    }
    if (--m->refs <= 0) m->used = 0;
    ml_mq_unlock_fn();
    return 0;
}

int mq_unlink(const char *name) {
    int i;
    if (!ml_mq_name_ok(name)) {
        errno = EINVAL;
        return -1;
    }
    ml_mq_lock_fn();
    for (i = 0; i < ML_MQ_MAX; i++) {
        if (ml_mqs[i].used && strcmp(ml_mqs[i].name, name) == 0) {
            ml_mqs[i].used = 0;
            ml_mq_unlock_fn();
            return 0;
        }
    }
    ml_mq_unlock_fn();
    errno = ENOENT;
    return -1;
}

#endif /* LIBC_MQUEUE_OPEN_H */
