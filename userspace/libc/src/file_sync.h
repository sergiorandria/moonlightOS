/*
 * file_sync.h - memory locking and sync helpers.
 *
 * Verbatim split from file.c; included only by file.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers
 * and file state defined in earlier unity headers.
 */
#ifndef LIBC_FILE_SYNC_H
#define LIBC_FILE_SYNC_H

/* ---- locking / sync (no paging: validate, succeed) ---- */

int mlock(const void *addr, size_t len) {
    if (!addr || len == 0) {
        errno = EINVAL;
        return -1;
    }
    return 0; /* always resident: static arenas, no swap */
}

int munlock(const void *addr, size_t len) {
    if (!addr || len == 0) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

int msync(void *addr, size_t len, int flags) {
    if (!addr || len == 0) {
        errno = EINVAL;
        return -1;
    }
    if (flags & ~(MS_ASYNC | MS_SYNC | MS_INVALIDATE)) {
        errno = EINVAL;
        return -1;
    }
    if ((uintptr_t)addr & 4095) {
        errno = EINVAL; /* msync needs a page-aligned base */
        return -1;
    }
    return 0; /* store-through: nothing to write back */
}

void *mremap(void *old, size_t oldlen, size_t newlen, int flags, ...) {
    void *n;
    /* Bump-arena: no in-place growth; allocate fresh, copy the common
     * prefix, keep the old mapping live (munmap never reclaims). */
    if (!old || oldlen == 0 || newlen == 0) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    if (flags & ~(MREMAP_MAYMOVE | MREMAP_FIXED)) {
        errno = EINVAL;
        return MAP_FAILED;
    }
    n = mmap(0, newlen, PROT_READ | PROT_WRITE,
             MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (n == MAP_FAILED) return MAP_FAILED;
    memcpy(n, old, oldlen < newlen ? oldlen : newlen);
    return n;
}

int mlockall(int flags) {
    if (flags & ~(MCL_CURRENT | MCL_FUTURE)) {
        errno = EINVAL;
        return -1;
    }
    return 0; /* always resident */
}

int munlockall(void) { return 0; }

#endif /* LIBC_FILE_SYNC_H */
