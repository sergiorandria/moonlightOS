/*
 * file_perms.h - umask, chmod and chown operations.
 *
 * Verbatim split from file.c; included only by file.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers
 * and file state defined in earlier unity headers.
 */
#ifndef LIBC_FILE_PERMS_H
#define LIBC_FILE_PERMS_H

/* ---- permissions (owner model: bits accepted + ignored) ---- */

static mode_t ml_umask = 0;

mode_t umask(mode_t mask) {
    mode_t old = ml_umask;
    ml_umask = mask & 0777;
    return old;
}

int chmod(const char *path, mode_t mode) {
    struct stat st;
    (void)mode; /* accepted, ignored: files are always 0644 */
    if (!path) {
        errno = EINVAL;
        return -1;
    }
    /* Validate the target; the mode itself needs no storage. */
    if (stat(path, &st) != 0) return -1;
    return 0;
}

int fchmod(int fd, mode_t mode) {
    struct stat st;
    (void)mode;
    if (fstat(fd, &st) != 0) return -1;
    return 0;
}

static int ml_chown_ok(uid_t uid, gid_t gid) {
    /* The only user is 0; -1 means "leave alone" (POSIX). */
    if ((uid == 0 || uid == (uid_t)-1) && (gid == 0 || gid == (gid_t)-1))
        return 0;
    errno = EPERM;
    return -1;
}

int chown(const char *path, uid_t uid, gid_t gid) {
    struct stat st;
    if (!path) {
        errno = EINVAL;
        return -1;
    }
    if (stat(path, &st) != 0) return -1;
    return ml_chown_ok(uid, gid);
}

int fchown(int fd, uid_t uid, gid_t gid) {
    struct stat st;
    if (fstat(fd, &st) != 0) return -1;
    return ml_chown_ok(uid, gid);
}

int lchown(const char *path, uid_t uid, gid_t gid) {
    return chown(path, uid, gid); /* no symlinks: same call */
}

#endif /* LIBC_FILE_PERMS_H */
