/* host_x86_64.c - native x86_64 Linux backend for the Moonlight Linux ABI.
 *
 * MoonlightOS exposes a Linux-ABI personality whose numbers and layouts are
 * the rv64 asm-generic ones (userspace/abi/linux_abi.h).  Rather than fork
 * the libc for every architecture, this file keeps that frozen ABI and
 * translates each call to the x86_64 Linux syscall ABI.  The result is the
 * same freestanding libc and application running directly on an x86_64
 * Linux host, without QEMU or a RISC-V kernel.
 */
#if defined(__x86_64__) && defined(MOONLIGHT_HOST_X86_64)

#include <stdint.h>
#include "linux_abi.h"

/* x86_64 kernel struct stat (asm/stat.h), 144 bytes.  lx_stat_t is the
 * 128-byte rv64 layout used by the rest of the libc, so newfstatat/fstat
 * land in a temporary and are converted below. */
struct host_timespec {
    int64_t tv_sec;
    int64_t tv_nsec;
};

struct host_stat {
    uint64_t st_dev;
    uint64_t st_ino;
    uint64_t st_nlink;
    uint32_t st_mode;
    uint32_t st_uid;
    uint32_t st_gid;
    uint32_t __pad0;
    uint64_t st_rdev;
    int64_t st_size;
    int64_t st_blksize;
    int64_t st_blocks;
    struct host_timespec st_atim;
    struct host_timespec st_mtim;
    struct host_timespec st_ctim;
    int64_t __unused[3];
};

_Static_assert(sizeof(struct host_stat) == 144, "x86_64 stat layout");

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

/* Map a Moonlight Linux (rv64 asm-generic) syscall number to x86_64. */
static long host_nr(long nr)
{
    switch (nr) {
    /* files */
    case LX_SYS_openat: return 257;
    case LX_SYS_close: return 3;
    case LX_SYS_read: return 0;
    case LX_SYS_write: return 1;
    case LX_SYS_lseek: return 8;
    case LX_SYS_readv: return 19;
    case LX_SYS_writev: return 20;
    case LX_SYS_pread64: return 17;
    case LX_SYS_pwrite64: return 18;
    case LX_SYS_getdents64: return 217;
    case LX_SYS_getcwd: return 79;
    case LX_SYS_dup: return 32;
    case LX_SYS_dup3: return 292;
    case LX_SYS_fcntl: return 72;
    case LX_SYS_ioctl: return 16;
    case LX_SYS_flock: return 73;
    case LX_SYS_mknodat: return 259;
    case LX_SYS_mkdirat: return 258;
    case LX_SYS_unlinkat: return 263;
    case LX_SYS_symlinkat: return 266;
    case LX_SYS_linkat: return 265;
    case LX_SYS_renameat2: return 316;
    case LX_SYS_readlinkat: return 267;
    case LX_SYS_truncate: return 76;
    case LX_SYS_ftruncate: return 77;
    case LX_SYS_faccessat: return 269;
    case LX_SYS_chdir: return 80;
    case LX_SYS_fchdir: return 81;
    case LX_SYS_fchmodat: return 268;
    case LX_SYS_fchownat: return 260;
    case LX_SYS_pipe2: return 293;
    case LX_SYS_utimensat: return 280;
    case LX_SYS_statx: return 332;

    /* process / scheduling */
    case LX_SYS_exit: return 60;
    case LX_SYS_exit_group: return 231;
    case LX_SYS_set_tid_address: return 218;
    case LX_SYS_clone: return 56;
    case LX_SYS_execve: return 59;
    case LX_SYS_wait4: return 61;
    case LX_SYS_getpid: return 39;
    case LX_SYS_getppid: return 110;
    case LX_SYS_getuid: return 102;
    case LX_SYS_geteuid: return 107;
    case LX_SYS_getgid: return 104;
    case LX_SYS_getegid: return 108;
    case LX_SYS_gettid: return 186;
    case LX_SYS_kill: return 62;
    case LX_SYS_tgkill: return 234;
    case LX_SYS_sched_yield: return 24;

    /* memory */
    case LX_SYS_brk: return 12;
    case LX_SYS_munmap: return 11;
    case LX_SYS_mmap: return 9;
    case LX_SYS_mprotect: return 10;
    case LX_SYS_madvise: return 28;

    /* time / signals */
    case LX_SYS_nanosleep: return 35;
    case LX_SYS_clock_gettime: return 228;
    case LX_SYS_clock_getres: return 229;
    case LX_SYS_clock_nanosleep: return 230;
    case LX_SYS_gettimeofday: return 96;
    case LX_SYS_pselect6: return 270;
    case LX_SYS_ppoll: return 271;
    case LX_SYS_rt_sigpending: return 127;
    case LX_SYS_rt_sigtimedwait: return 128;
    case LX_SYS_futex: return 202;
    case LX_SYS_getrandom: return 318;
    case LX_SYS_uname: return 63;

    /* sockets */
    case LX_SYS_socket: return 41;
    case LX_SYS_socketpair: return 53;
    case LX_SYS_bind: return 49;
    case LX_SYS_listen: return 50;
    case LX_SYS_accept: return 43;
    case LX_SYS_connect: return 42;
    case LX_SYS_getsockname: return 51;
    case LX_SYS_getpeername: return 52;
    case LX_SYS_sendto: return 44;
    case LX_SYS_recvfrom: return 45;
    case LX_SYS_setsockopt: return 54;
    case LX_SYS_getsockopt: return 55;
    case LX_SYS_shutdown: return 48;
    case LX_SYS_accept4: return 288;

    default:
        return -1;
    }
}

long __ml_host_raw6(long nr, long a0, long a1, long a2, long a3, long a4,
                    long a5)
{
    long hnr;

    /* The one structural mismatch: rv64 struct stat is 128 bytes, the
     * x86_64 kernel struct is 144.  Convert in both directions. */
    if (nr == LX_SYS_newfstatat || nr == LX_SYS_fstat) {
        struct host_stat hs;
        long r = (nr == LX_SYS_newfstatat)
                     ? host_syscall6(262, a0, a1, (long)&hs, a3, 0, 0)
                     : host_syscall6(5, a0, (long)&hs, 0, 0, 0, 0);
        if (r == 0) copy_stat((lx_stat_t *)a2, &hs);
        return r;
    }

    hnr = host_nr(nr);
    if (hnr < 0) return -LX_ENOSYS;
    return host_syscall6(hnr, a0, a1, a2, a3, a4, a5);
}

#endif /* __x86_64__ && MOONLIGHT_HOST_X86_64 */
