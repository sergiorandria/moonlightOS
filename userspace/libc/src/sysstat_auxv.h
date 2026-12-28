/*
 * sysstat_auxv.h - fixed capability aux vector table.
 *
 * Verbatim split from sysstat.c; included only by sysstat.c in the
 * libc single-TU build. Not standalone: shares process-local state
 * and helpers declared in sysstat.c and earlier unity headers.
 */
#ifndef LIBC_SYSSTAT_AUXV_H
#define LIBC_SYSSTAT_AUXV_H

/* ---- aux vector (fixed capability table) ---- */

static unsigned char ml_aux_random[16] = {
    0x9e, 0x37, 0x79, 0xb9, 0x45, 0x9a, 0xc3, 0x1f,
    0x6d, 0x8a, 0x2b, 0x0e, 0xf4, 0x11, 0x5c, 0xd8
};
static char ml_aux_execfn[] = "/init";

unsigned long getauxval(unsigned long type) {
    switch (type) {
    case AT_PAGESZ:
        return 4096;
    case AT_CLKTCK:
        return 100; /* Linux USER_HZ (sysconf _SC_CLK_TCK is the 10MHz tick) */
    case AT_UID:
    case AT_EUID:
    case AT_GID:
    case AT_EGID:
        return 0; /* single user (matches getuid()/getgid()) */
    case AT_SECURE:
        return 0; /* no setuid binaries exist */
    case AT_PHDR:
    case AT_PHENT:
    case AT_PHNUM:
    case AT_ENTRY:
    case AT_BASE:
    case AT_FLAGS:
    case AT_NOTELF:
    case AT_HWCAP:
    case AT_HWCAP2:
        return 0;
    case AT_RANDOM:
        return (unsigned long)ml_aux_random;
    case AT_EXECFN:
        return (unsigned long)ml_aux_execfn;
    case AT_NULL:
    case AT_IGNORE:
    case AT_EXECFD:
        return 0;
    default:
        errno = ENOENT; /* glibc: unknown type */
        return 0;
    }
}

#endif /* LIBC_SYSSTAT_AUXV_H */
