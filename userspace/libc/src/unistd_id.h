/*
 * unistd_id.h - identity setters, fchdir and hostname override.
 *
 * Verbatim split from unistd.c; included only by unistd.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers and
 * weak managed-fd hooks defined in earlier unity headers.
 */
#ifndef LIBC_UNISTD_ID_H
#define LIBC_UNISTD_ID_H

static int ml_set_id(unsigned long v) {
    /* The only user is 0; (uid_t)-1 / (gid_t)-1 means "leave alone".
     * Both id types are 32-bit unsigned, so -1 arrives as 0xFFFFFFFF
     * (a 64-bit -1 is accepted too for direct unsigned-long callers). */
    if (v == 0 || (unsigned int)v == (unsigned int)-1) return 0;
    errno = EPERM;
    return -1;
}

int setuid(uid_t uid) { return ml_set_id(uid); }

int setgid(gid_t gid) { return ml_set_id(gid); }

int seteuid(uid_t uid) { return ml_set_id(uid); }

int setegid(gid_t gid) { return ml_set_id(gid); }

int fchdir(int fd) {
    /* Flat single-root VFS (chdir only accepts "/" and "."): any live
     * fd validates the call; the directory itself is always the root. */
    long r = __ml_call6(LX_SYS_fcntl, (long)fd, (long)F_GETFL, 0, 0, 0,
                        0);
    if (__ml_ret(r) != 0) return -1; /* errno from fcntl (EBADF) */
    return 0;
}

/* Hostname override (process-local): sethostname stores, gethostname
 * prefers the override, matching uname().nodename. Kernel uname has
 * no set call; single-user image, so a libc cell is the real store. */
static char ml_hostname[65] = "";
static int ml_hostname_set = 0;

int sethostname(const char *name, size_t n) {
    size_t i;
    if (!name) {
        errno = EFAULT;
        return -1;
    }
    if (n == 0 || n >= sizeof(ml_hostname)) {
        errno = EINVAL;
        return -1;
    }
    for (i = 0; i < n; i++) {
        char c = name[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '.' || c == '-' ||
                 c == '_';
        if (!ok) {
            errno = EINVAL;
            return -1;
        }
    }
    memcpy(ml_hostname, name, n);
    ml_hostname[n] = '\0';
    ml_hostname_set = 1;
    return 0;
}

int __ml_hostname_override(char *buf, size_t n) {
    size_t l;
    if (!ml_hostname_set) return -1;
    l = strlen(ml_hostname);
    if (l >= n) return -1;
    memcpy(buf, ml_hostname, l + 1);
    return 0;
}

#endif /* LIBC_UNISTD_ID_H */
