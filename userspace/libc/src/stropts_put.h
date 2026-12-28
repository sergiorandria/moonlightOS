/*
 * stropts_put.h - data-part send operations.
 *
 * Verbatim split from stropts.c; included only by stropts.c in the
 * libc single-TU build. Not standalone: shares strbuf and fd
 * validation helpers defined in earlier unity headers.
 */
#ifndef LIBC_STROPTS_PUT_H
#define LIBC_STROPTS_PUT_H

int putmsg(int fd, const struct strbuf *ctl, const struct strbuf *dat,
           int flags) {
    size_t off = 0;
    if (ml_strbuf_ok(ctl) != 0 || ml_strbuf_ok(dat) != 0) return -1;
    /* A control payload has nowhere to go (no multiplexor below). */
    if (ctl && ctl->len > 0) {
        errno = EINVAL;
        return -1;
    }
    if (flags != 0 && flags != RS_HIPRI && flags != MSG_HIPRI) {
        errno = EINVAL;
        return -1;
    }
    if (ml_fd_live(fd) != 0) return -1;
    if (!dat || !dat->buf || dat->len <= 0) return 0;
    /* Byte streams have no message boundaries: loop the data part
     * through write until it is all accepted. */
    while (off < (size_t)dat->len) {
        ssize_t w =
            write(fd, dat->buf + off, (size_t)dat->len - off);
        if (w < 0) return -1;
        if (w == 0) {
            errno = EIO;
            return -1;
        }
        off += (size_t)w;
    }
    return 0;
}

int putpmsg(int fd, const struct strbuf *ctl, const struct strbuf *dat,
            int band, int flags) {
    if (band != 0) {
        errno = EINVAL;
        return -1;
    }
    return putmsg(fd, ctl, dat, flags);
}

#endif /* LIBC_STROPTS_PUT_H */
