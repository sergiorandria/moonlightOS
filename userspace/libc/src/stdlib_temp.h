/*
 * stdlib_temp.h - temp names, realpath and qsort_r.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_TEMP_H
#define LIBC_STDLIB_TEMP_H

/* ---- mkdtemp/mktemp/realpath ---- */

char *mkdtemp(char *t) {
    size_t len, i;
    int tries;
    unsigned long long salt;
    if (!t) {
        errno = EINVAL;
        return 0;
    }
    len = strlen(t);
    if (len < 6 || strcmp(t + len - 6, "XXXXXX") != 0) {
        errno = EINVAL;
        return 0;
    }
    salt = (unsigned long long)time(0) ^ ((unsigned long long)getpid()
                                          << 32);
    for (tries = 0; tries < 100; tries++) {
        salt = salt * 6364136223846793005ull + 1442695040888963407ull;
        for (i = 0; i < 6; i++)
            t[len - 6 + i] = ml_b62[(salt >> (6 * i)) % 62];
        if (mkdir(t, 0700) == 0) return t;
        if (errno != EEXIST) return 0;
    }
    errno = EEXIST;
    return 0;
}

char *mktemp(char *t) {
    size_t len, i;
    if (!t) {
        errno = EINVAL;
        return 0;
    }
    len = strlen(t);
    if (len < 6 || strcmp(t + len - 6, "XXXXXX") != 0) {
        errno = EINVAL;
        return 0;
    }
    for (i = 0; i < 6; i++) t[len - 6 + i] = ml_b62[i * 7 % 62];
    t[len] = '\0';
    return t;
}

char *realpath(const char *path, char *out) {
    char tmp[256];
    size_t i, start = 0, n;
    char *dst;
    if (!path) {
        errno = EINVAL;
        return 0;
    }
    /* Flat single-root VFS: normalize to "/basename" (resolve a
     * trailing symlink once, like the kernel open path). */
    n = strlen(path);
    if (n >= sizeof(tmp)) {
        errno = ENAMETOOLONG;
        return 0;
    }
    memcpy(tmp, path, n + 1);
    while (n > 0 && tmp[n - 1] == '/') tmp[--n] = '\0';
    for (i = 0; i < n; i++)
        if (tmp[i] == '/') start = i + 1;
    /* POSIX 2008: a NULL output buffer is allocated and owned by the
     * caller. A static buffer here was process-global state and raced
     * across threads (N9). */
    dst = out;
    if (!dst) {
        dst = malloc(n + 2);
        if (!dst) {
            errno = ENOMEM;
            return 0;
        }
    }
    dst[0] = '/';
    memcpy(dst + 1, tmp + start, n - start + 1);
    /* Validate existence (realpath must fail ENOENT for missing). */
    if (access(dst[1] ? dst + 1 : ".", F_OK) != 0) {
        if (!out) free(dst); /* never leak the caller-owned allocation */
        return 0;
    }
    return dst;
}

/* ---- qsort_r (same quicksort engine, comparator carries arg) ---- */

void qsort_r(void *base, size_t n, size_t sz,
             int (*cmp)(const void *, const void *, void *), void *arg) {
    unsigned char *b;
    if (!base || !cmp || sz == 0) return;
    b = base;
    /* Lomuto partition, tail recursion on the larger side. */
    while (n > 1) {
        size_t lo = 0, hi = n - 1, p;
        unsigned char *pivot;
        if (n < 16) {
            size_t i, j;
            for (i = 1; i < n; i++) {
                j = i;
                while (j > 0 &&
                       cmp(b + j * sz, b + (j - 1) * sz, arg) < 0) {
                    ml_swap(b + j * sz, b + (j - 1) * sz, sz);
                    j--;
                }
            }
            return;
        }
        pivot = b + (n / 2) * sz;
        ml_swap(pivot, b + hi * sz, sz);
        p = lo;
        for (lo = 0; lo < hi; lo++) {
            if (cmp(b + lo * sz, b + hi * sz, arg) < 0) {
                ml_swap(b + lo * sz, b + p * sz, sz);
                p++;
            }
        }
        ml_swap(b + p * sz, b + hi * sz, sz);
        /* Recurse into the smaller half, loop on the larger. */
        if (p < n - p - 1) {
            qsort_r(b, p, sz, cmp, arg);
            b += (p + 1) * sz;
            n -= p + 1;
        } else {
            qsort_r(b + (p + 1) * sz, n - p - 1, sz, cmp, arg);
            n = p;
        }
    }
}

/* ---- mkostemp/mkostemps (mkstemp + O_CLOEXEC via fcntl) ---- */

int mkostemp(char *t, int flags) {
    int fd, f;
    if (flags & ~(O_CLOEXEC | O_CREAT | O_EXCL | O_RDWR | O_WRONLY)) {
        errno = EINVAL;
        return -1;
    }
    fd = ml_mkstemp(t, 0);
    if (fd < 0) return -1;
    if (flags & O_CLOEXEC) {
        f = fcntl(fd, F_GETFD);
        if (f >= 0) fcntl(fd, F_SETFD, f | FD_CLOEXEC);
    }
    return fd;
}

int mkostemps(char *t, int suffixlen, int flags) {
    int fd, f;
    if (flags & ~(O_CLOEXEC | O_CREAT | O_EXCL | O_RDWR | O_WRONLY)) {
        errno = EINVAL;
        return -1;
    }
    fd = ml_mkstemp(t, suffixlen);
    if (fd < 0) return -1;
    if (flags & O_CLOEXEC) {
        f = fcntl(fd, F_GETFD);
        if (f >= 0) fcntl(fd, F_SETFD, f | FD_CLOEXEC);
    }
    return fd;
}


#endif /* LIBC_STDLIB_TEMP_H */
