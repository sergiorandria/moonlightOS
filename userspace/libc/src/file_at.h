/*
 * file_at.h - fchmodat and fchownat wrappers.
 *
 * Verbatim split from file.c; included only by file.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers
 * and file state defined in earlier unity headers.
 */
#ifndef LIBC_FILE_AT_H
#define LIBC_FILE_AT_H

/* ---- fchmodat/fchownat ---- */

int fchmodat(int dirfd, const char *path, mode_t mode, int flags) {
    (void)flags;
    if (dirfd != AT_FDCWD) {
        errno = EBADF;
        return -1;
    }
    return chmod(path, mode);
}

int fchownat(int dirfd, const char *path, uid_t uid, gid_t gid,
             int flags) {
    (void)flags;
    if (dirfd != AT_FDCWD) {
        errno = EBADF;
        return -1;
    }
    return chown(path, uid, gid);
}

#endif /* LIBC_FILE_AT_H */
