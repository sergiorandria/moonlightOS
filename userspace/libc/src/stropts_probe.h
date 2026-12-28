/*
 * stropts_probe.h - STREAMS probe and strbuf and fd validation.
 *
 * Verbatim split from stropts.c; included only by stropts.c in the
 * libc single-TU build. Not standalone: shares strbuf and fd
 * validation helpers defined in earlier unity headers.
 */
#ifndef LIBC_STROPTS_PROBE_H
#define LIBC_STROPTS_PROBE_H

int isastream(int fd) {
    /* The whole truth: validate the fd (errno from fcntl), then
     * report that no STREAMS module is pushed. */
    if (fcntl(fd, F_GETFD) != 0) return 0;
    return 0;
}

/* Validate one strbuf: NULL means "absent" (allowed); otherwise the
 * length must be >= 0 and a positive maxlen needs a buffer. */
static int ml_strbuf_ok(const struct strbuf *b) {
    if (!b) return 0;
    if (b->maxlen < 0 || b->len < 0) {
        errno = EINVAL;
        return -1;
    }
    if (b->maxlen > 0 && !b->buf) {
        errno = EFAULT;
        return -1;
    }
    return 0;
}

static int ml_fd_live(int fd) {
    if (fcntl(fd, F_GETFD) != 0) return -1; /* errno already set */
    return 0;
}

#endif /* LIBC_STROPTS_PROBE_H */
