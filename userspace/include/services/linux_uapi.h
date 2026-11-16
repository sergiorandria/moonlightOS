#ifndef V2_LINUX_UAPI_H
#define V2_LINUX_UAPI_H

/* services/linux_uapi.h - the Linux rv64 syscall numbers, userspace mirror.
 *
 * rv64 Linux uses the asm-generic table (arch/riscv does not override it),
 * so these numbers are ABI, not policy: a statically linked rv64 binary
 * issues exactly these in a7. The point of the mirror is that a program
 * written against Linux - not against MoonlightOS - is what the personality
 * consumes.
 *
 * The kernel's copy is kernel/linux_abi.h. They are two files on purpose:
 * the kernel cannot include a userspace path, and userspace must not include
 * kernel internals. tests/test_abi_sync.c static-asserts that the two agree,
 * so a number edited on one side is a build failure in the gate rather than
 * a program that silently calls the wrong thing.
 *
 * Only the subset the stage-1 personality translates is listed. A number
 * that is not here is not "unsupported" by accident: adding one means adding
 * a translator case and its bounds, in that order.
 */

#define LIN_SYS_WRITE 64      /* (fd, buf, count) -> bytes written */
#define LIN_SYS_WRITEV 66     /* (fd, iov, iovcnt) -> bytes written; stdio uses
                               * this, not write, to flush a buffer */
#define LIN_SYS_READ 63       /* (fd, buf, count) -> bytes read */
#define LIN_SYS_CLOSE 57      /* (fd) -> 0 */
#define LIN_SYS_OPENAT 56     /* (dirfd, path, flags, mode) -> fd */
#define LIN_SYS_GETCWD 17     /* (buf, size) -> length incl. NUL */
#define LIN_SYS_EXIT 93       /* (code) -> does not return */
#define LIN_SYS_EXIT_GROUP 94 /* (code) -> does not return */
#define LIN_SYS_GETPID 172    /* () -> pid */
#define LIN_SYS_GETTID 178    /* () -> tid */
#define LIN_SYS_GETUID 174    /* () -> uid (0) */
#define LIN_SYS_GETEUID 175   /* () -> euid (0) */
#define LIN_SYS_GETGID 176    /* () -> gid (0) */
#define LIN_SYS_GETEGID 177   /* () -> egid (0) */
#define LIN_SYS_BRK 214       /* (addr) -> new break, or the old one on failure */

/* The startup shim: every static binary issues these before main(). */
#define LIN_SYS_SET_TID_ADDRESS 96  /* (tidptr) -> tid */
#define LIN_SYS_SET_ROBUST_LIST 99  /* (head, len) -> 0 */
#define LIN_SYS_RT_SIGACTION 134    /* (sig, act, old, sigsetsize) */
#define LIN_SYS_RT_SIGPROCMASK 135  /* (how, set, old, sigsetsize) -> 0 */
#define LIN_SYS_UNAME 160           /* (buf) -> 0, fills 6 x 65 bytes */
#define LIN_SYS_MPROTECT 226        /* (addr, len, prot) -> 0 or -ENOMEM */
#define LIN_SYS_CLOCK_GETTIME 113   /* (clockid, ts) -> 0, or -ENOSYS */
#define LIN_SYS_CLOCK_GETRES 114    /* (clockid, ts) -> 0, or -ENOSYS */
#define LIN_SYS_SCHED_YIELD 124     /* () -> 0, after a real reschedule */
#define LIN_SYS_PRLIMIT64 261       /* (pid, res, new, old) -> 0 */
#define LIN_SYS_MUNMAP 215        /* (addr, len) -> 0 */
#define LIN_SYS_MMAP 222          /* (addr, len, prot, flags, fd, off) -> addr or
                                   * a negative value (the libc turns that into
                                   * MAP_FAILED). Only anonymous private RW is
                                   * honoured; anything else is -ENOSYS. */
#define LIN_PROT_READ 0x1UL
#define LIN_PROT_WRITE 0x2UL
#define LIN_MAP_PRIVATE 0x02UL
#define LIN_MAP_ANONYMOUS 0x20UL

/* Resources prlimit64 answers, and RLIM_INFINITY for the ones nothing here
 * enforces. The values are the kernel's real bounds, not a second copy: the
 * kernel static-asserts them against NTHREADS and V2_VPN_SLOTS. */
#define LIN_RLIMIT_CPU 0
#define LIN_RLIMIT_FSIZE 1
#define LIN_RLIMIT_DATA 2
#define LIN_RLIMIT_STACK 3
#define LIN_RLIMIT_CORE 4
#define LIN_RLIMIT_RSS 5
#define LIN_RLIMIT_NPROC 6
#define LIN_RLIMIT_NOFILE 7
#define LIN_RLIMIT_MEMLOCK 8
#define LIN_RLIMIT_AS 9
#define LIN_RLIM_INFINITY (~0ULL)
#define LIN_RLIMIT_NOFILE_VAL 8ULL                /* the descriptor table */
#define LIN_RLIMIT_NPROC_VAL 11ULL                /* NTHREADS */
#define LIN_RLIMIT_AS_VAL (64ULL * 4096ULL)       /* V2_VPN_SLOTS * 4 KiB */
#define LIN_RLIMIT_CORE_VAL 0ULL
#define LIN_RLIMIT_DATA_VAL LIN_RLIMIT_AS_VAL     /* brk grows in the same window */
#define LIN_RLIMIT_STACK_VAL LIN_RLIMIT_AS_VAL

/* Clock ids that answer: the MONOTONIC family (time since boot, from the same
 * counter the scheduler ticks on). CLOCK_REALTIME is -ENOSYS: there is no RTC
 * and no epoch, and a timestamp that guesses the date is worse than none. */
#define LIN_CLOCK_REALTIME 0
#define LIN_CLOCK_MONOTONIC 1
#define LIN_CLOCK_MONOTONIC_RAW 4
#define LIN_CLOCK_MONOTONIC_COARSE 6
#define LIN_CLOCK_BOOTTIME 7

/* Same timebase the kernel's scheduler ticks on (TICK_DELTA = 100 ms), stated
 * identically on both sides so a drift is a build error, not a wrong
 * timestamp. When the DTB timebase-frequency is parsed, both move together. */
#define LIN_TIMEBASE_HZ 10000000ULL
#define LIN_CLOCK_RES_NS (1000000000ULL / LIN_TIMEBASE_HZ) /* 100 ns per tick */

/* struct utsname: six 65-byte NUL-terminated fields (390 bytes total). The
 * translator has no short form: a smaller buffer is -EINVAL. */
#define LIN_UTS_FIELD_LEN 65
#define LIN_UTS_FIELDS 6
#define LIN_UTS_BYTES (LIN_UTS_FIELD_LEN * LIN_UTS_FIELDS)

/* writev's iovec bound. struct iovec is two 64-bit words (base, len), and the
 * kernel copies the whole array into a fixed buffer before writing, so a
 * count above this is -EINVAL - the same answer Linux gives an absurd count. */
#define LIN_IOV_MAX 8
#define LIN_IOV_BYTES (LIN_IOV_MAX * 16UL)

/* asm-generic/errno-base.h, the subset the translator returns. */
#define LIN_EPERM 1
#define LIN_ENOENT 2
#define LIN_EBADF 9
#define LIN_ENOMEM 12
#define LIN_EINVAL 22
#define LIN_EMFILE 24
#define LIN_ERANGE 34
#define LIN_ENOSYS 38

#endif /* V2_LINUX_UAPI_H */
