/*
 * file_mmap.h - mmap and memory advice wrappers.
 *
 * Verbatim split from file.c; included only by file.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers
 * and file state defined in earlier unity headers.
 */
#ifndef LIBC_FILE_MMAP_H
#define LIBC_FILE_MMAP_H

void *mmap(void *addr, size_t len, int prot, int flags, int fd, long off) {
    long r = __ml_call6(LX_SYS_mmap, (long)addr, (long)len, prot, flags,
                        fd, off);
    if (r < 0 && r >= -4095) {
        errno = (int)-r;
        return MAP_FAILED;
    }
    return (void *)r;
}

int munmap(void *addr, size_t len) {
    return (int)__ml_ret(__ML_SYS2(LX_SYS_munmap, addr, len));
}

int mprotect(void *addr, size_t len, int prot) {
    return (int)__ml_ret(__ML_SYS3(LX_SYS_mprotect, addr, len, prot));
}

int madvise(void *addr, size_t len, int advice) {
    return (int)__ml_ret(__ML_SYS3(LX_SYS_madvise, addr, len, advice));
}

#endif /* LIBC_FILE_MMAP_H */
