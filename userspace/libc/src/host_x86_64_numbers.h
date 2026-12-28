/*
 * host_x86_64_numbers.h - rv64 asm-generic to x86_64 syscall number mapping.
 *
 * Verbatim split from host_x86_64.c; included only by host_x86_64.c
 * inside the x86_64 host gate. Not standalone: shares stat layout,
 * syscall helper and number translation in this TU.
 */
#ifndef LIBC_HOST_X86_64_NUMBERS_H
#define LIBC_HOST_X86_64_NUMBERS_H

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

#endif /* LIBC_HOST_X86_64_NUMBERS_H */
