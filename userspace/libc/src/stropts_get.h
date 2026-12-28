/*
 * stropts_get.h - data-part receive operations.
 *
 * Verbatim split from stropts.c; included only by stropts.c in the
 * libc single-TU build. Not standalone: shares strbuf and fd
 * validation helpers defined in earlier unity headers.
 */
#ifndef LIBC_STROPTS_GET_H
#define LIBC_STROPTS_GET_H

int getmsg(int fd, struct strbuf *ctl, struct strbuf *dat, int *flags) {
    ssize_t r;
    if (!flags) {
        errno = EFAULT;
        return -1;
    }
    if (ml_strbuf_ok(ctl) != 0 || ml_strbuf_ok(dat) != 0) return -1;
    if (ml_fd_live(fd) != 0) return -1;
    /* No control channel: report zero control bytes when asked. */
    if (ctl) ctl->len = 0;
    *flags = 0;
    if (!dat || !dat->buf || dat->maxlen == 0) {
        if (dat) dat->len = 0;
        return 0;
    }
    r = read(fd, dat->buf, (size_t)dat->maxlen);
    if (r < 0) {
        if (dat) dat->len = -1;
        return -1;
    }
    dat->len = (int)r;
    return 0;
}

int getpmsg(int fd, struct strbuf *ctl, struct strbuf *dat, int *band,
            int *flags) {
    if (!band) {
        errno = EFAULT;
        return -1;
    }
    if (getmsg(fd, ctl, dat, flags) != 0) return -1;
    *band = 0; /* single band on a byte stream */
    return 0;
}

#endif /* LIBC_STROPTS_GET_H */
