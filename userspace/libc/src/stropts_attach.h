/*
 * stropts_attach.h - attach and detach verdicts.
 *
 * Verbatim split from stropts.c; included only by stropts.c in the
 * libc single-TU build. Not standalone: shares strbuf and fd
 * validation helpers defined in earlier unity headers.
 */
#ifndef LIBC_STROPTS_ATTACH_H
#define LIBC_STROPTS_ATTACH_H

int fattach(int fd, const char *path) {
    if (!path) {
        errno = EFAULT;
        return -1;
    }
    if (ml_fd_live(fd) != 0) return -1;
    if (path[0] == '\0' || strlen(path) >= 256) {
        errno = EINVAL;
        return -1;
    }
    /* The path must name something real before the STREAMS verdict. */
    if (access(path, F_OK) != 0) return -1;
    errno = ENOSTR; /* fd is not a STREAMS device */
    return -1;
}

int fdetach(const char *path) {
    if (!path) {
        errno = EFAULT;
        return -1;
    }
    if (path[0] == '\0' || strlen(path) >= 256) {
        errno = EINVAL;
        return -1;
    }
    if (access(path, F_OK) != 0) return -1;
    errno = ENOSTR; /* nothing attached (no STREAMS devices exist) */
    return -1;
}

#endif /* LIBC_STROPTS_ATTACH_H */
