/*
 * host_x86_64_syscall.h - raw syscall trampoline and rv64 stat conversion.
 *
 * Verbatim split from host_x86_64.c; included only by host_x86_64.c
 * inside the x86_64 host gate. Not standalone: shares stat layout,
 * syscall helper and number translation in this TU.
 */
#ifndef LIBC_HOST_X86_64_SYSCALL_H
#define LIBC_HOST_X86_64_SYSCALL_H

static inline long host_syscall6(long nr, long a0, long a1, long a2,
                                 long a3, long a4, long a5)
{
    register long r10 __asm__("r10") = a3;
    register long r8 __asm__("r8") = a4;
    register long r9 __asm__("r9") = a5;
    register long rax __asm__("rax") = nr;
    __asm__ volatile("syscall"
                     : "+a"(rax)
                     : "D"(a0), "S"(a1), "d"(a2), "r"(r10), "r"(r8),
                       "r"(r9)
                     : "rcx", "r11", "memory");
    return rax;
}

static void copy_stat(lx_stat_t *out, const struct host_stat *in)
{
    out->st_dev = in->st_dev;
    out->st_ino = in->st_ino;
    out->st_mode = in->st_mode;
    out->st_nlink = (uint32_t)in->st_nlink;
    out->st_uid = in->st_uid;
    out->st_gid = in->st_gid;
    out->st_rdev = in->st_rdev;
    out->__pad1 = 0;
    out->st_size = in->st_size;
    out->st_blksize = (int32_t)in->st_blksize;
    out->__pad2 = 0;
    out->st_blocks = in->st_blocks;
    out->st_atime_sec = in->st_atim.tv_sec;
    out->st_atime_nsec = in->st_atim.tv_nsec;
    out->st_mtime_sec = in->st_mtim.tv_sec;
    out->st_mtime_nsec = in->st_mtim.tv_nsec;
    out->st_ctime_sec = in->st_ctim.tv_sec;
    out->st_ctime_nsec = in->st_ctim.tv_nsec;
    out->__unused[0] = 0;
    out->__unused[1] = 0;
}

#endif /* LIBC_HOST_X86_64_SYSCALL_H */
