/*
 * file_shm.h - POSIX shared memory name mapping.
 *
 * Verbatim split from file.c; included only by file.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers
 * and file state defined in earlier unity headers.
 */
#ifndef LIBC_FILE_SHM_H
#define LIBC_FILE_SHM_H

/* ---- shm: VFS files named "shm.<name>" ---- */

static int ml_shm_name(const char *name, char *out, size_t cap) {
    size_t i = 0;
    if (!name || name[0] != '/' || name[1] == '\0') {
        errno = EINVAL;
        return -1;
    }
    /* Exactly one leading slash, then a VFS-ok name. */
    name++;
    while (name[i] != '\0') {
        char c = name[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                 (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (c == '/' || !ok || i >= 27) {
            errno = EINVAL;
            return -1;
        }
        i++;
    }
    if (i == 0 || name[0] == '-') {
        errno = EINVAL;
        return -1;
    }
    if (4 + i + 1 > cap) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(out, "shm.", 4);
    memcpy(out + 4, name, i + 1);
    return 0;
}

int shm_open(const char *name, int flags, mode_t mode) {
    char mapped[32];
    (void)mode; /* owner model: accepted, ignored */
    if (ml_shm_name(name, mapped, sizeof(mapped)) != 0) return -1;
    return open(mapped, flags, 0666);
}

int shm_unlink(const char *name) {
    char mapped[32];
    if (ml_shm_name(name, mapped, sizeof(mapped)) != 0) return -1;
    return unlink(mapped);
}

#endif /* LIBC_FILE_SHM_H */
