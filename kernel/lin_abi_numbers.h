/*
 * lin_abi_numbers.h - personality, descriptor, syscall, mmap, resource, clock, errno and uts constants.
 *
 * Verbatim split from linux_abi.h; included only by linux_abi.h in
 * each including single-TU build. Not standalone: depends on the
 * Linux ABI constants and types defined by earlier unity headers.
 */
#ifndef V2_LIN_ABI_NUMBERS_H
#define V2_LIN_ABI_NUMBERS_H

/* A thread's personality. 0 is a native V2 thread: it owns only V2 numbers
 * and a foreign number is skipped exactly as it always was. */
#define LINUX_PERSONALITY 1

/* Descriptors. 0, 1 and 2 are the program's stdio; 3 and up are opened
 * devices. The stage-1 namespace is two character devices, because a Linux
 * thread holds no channel to the VFS server and a fabricated file tree would
 * only hide that gap (stage 2 gives the personality a server of its own).
 * A path outside the table is -ENOENT: the namespace is real and simply does
 * not contain it, which is what a program's fallback logic expects. */
#define LINUX_FD_STDOUT 1
#define LINUX_FD_STDERR 2
#define LIN_STDIO_MAX 3
#define LIN_FD_MAX 8
#define LIN_PATH_MAX 64

/* What a descriptor refers to. 0 means closed, so a slot needs no separate
 * "in use" bit and a reused thread cannot inherit another program's fds. */
#define LIN_FD_FREE 0
#define LIN_FD_STDIO 1
#define LIN_FD_NULL 2
#define LIN_FD_ZERO 3

/* The one directory descriptor this personality accepts. It has no directory
 * fds, so *at() calls are only meaningful with AT_FDCWD. */
#define LIN_AT_FDCWD (-100)

/* One write prints at most this many bytes and reports a short count. Linux
 * permits a partial write, so this is a legal implementation, not a lie, and
 * it bounds the kernel copy to one small buffer. */
#define LINUX_WRITE_MAX 256

/* writev(2): the shape stdio actually uses. musl's __stdio_write does not
 * call write(2) for a buffered flush - it builds an iovec array and calls
 * writev, so a personality that translates write but not writev prints
 * nothing at all from printf() and leaves no error behind (the library just
 * sees a failed final flush). That is why this is here rather than being
 * folded into write.
 *
 * IOV_MAX: musl's flush uses at most 2 iovecs; 8 is room for a program's own
 * writev without giving the kernel an unbounded array to walk. A larger count
 * is -EINVAL, which Linux also allows for an absurd count. */
#define LIN_IOV_MAX 8
#define LIN_IOV_BYTES (LIN_IOV_MAX * 16UL) /* struct iovec: base, len */

/* Numbers, mirroring userspace/include/services/linux_uapi.h (pinned equal by
 * tests/test_abi_sync.c). asm-generic/unistd.h is the rv64 table.
 *
 * The first block is the program's own calls. The second is the *startup
 * shim*: what libc issues before main() ever runs. Every compat layer that
 * boots real binaries (Starnix included) has to answer these or the binary
 * dies before it prints anything - which is exactly why the number set is
 * split this way rather than by "importance". */
#define LIN_SYS_WRITE 64
#define LIN_SYS_WRITEV 66 /* stdio's flush path: an iovec array, not one buffer */
#define LIN_SYS_READ 63
#define LIN_SYS_CLOSE 57
#define LIN_SYS_OPENAT 56
#define LIN_SYS_GETCWD 17
#define LIN_SYS_EXIT 93
#define LIN_SYS_EXIT_GROUP 94
#define LIN_SYS_GETPID 172
#define LIN_SYS_GETTID 178
#define LIN_SYS_GETUID 174
#define LIN_SYS_GETEUID 175
#define LIN_SYS_GETGID 176
#define LIN_SYS_GETEGID 177
#define LIN_SYS_KILL 129
#define LIN_SYS_TKILL 130
#define LIN_SYS_TGKILL 131
#define LIN_SYS_GETRANDOM 278
#define LIN_SYS_BRK 214

/* ---- startup shim ---- */
#define LIN_SYS_SET_TID_ADDRESS 96  /* (tidptr) -> tid */
#define LIN_SYS_SET_ROBUST_LIST 99  /* (head, len) -> 0 */
#define LIN_SYS_RT_SIGACTION 134    /* (sig, act, old, sigsetsize) */
#define LIN_SYS_RT_SIGPENDING 136
#define LIN_SYS_RT_SIGTIMEDWAIT 137
#define LIN_SYS_RT_SIGRETURN 139
#define LIN_SYS_RT_SIGPROCMASK 135  /* (how, set, old, sigsetsize) -> 0 */
#define LIN_SYS_UNAME 160           /* (buf) -> 0, fills 6 x 65 bytes */
#define LIN_SYS_MPROTECT 226        /* (addr, len, prot) -> 0 or -ENOMEM */
#define LIN_SYS_CLOCK_GETTIME 113   /* (clockid, ts) -> 0, or -ENOSYS */
#define LIN_SYS_CLOCK_GETRES 114    /* (clockid, ts) -> 0, or -ENOSYS */
#define LIN_SYS_SCHED_YIELD 124     /* () -> 0, after a real reschedule */
#define LIN_SYS_PRLIMIT64 261
#define LIN_SYS_MUNMAP 215
#define LIN_SYS_MMAP 222

/* mmap survives a translation only in the shape a libc actually uses it: an
 * anonymous private mapping that the kernel backs with fresh frames. Anything
 * else (file-backed, shared, MAP_FIXED, executable) is -ENOSYS rather than a
 * silent approximation - a program that asked for a file mapping must learn it
 * did not get one. */
#define LIN_PROT_READ 0x1UL
#define LIN_PROT_WRITE 0x2UL
#define LIN_MAP_PRIVATE 0x02UL
#define LIN_MAP_ANONYMOUS 0x20UL
#define LIN_MAP_FIXED 0x10UL
#define LIN_MAP_FAILED (~0UL) /* mmap's error value: no errno is set */       /* (pid, res, new, old) -> 0 */

/* Resources prlimit64 can answer (asm-generic numbering). The model is small
 * on purpose: a limit is reported only when this kernel really has one. */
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
#define LIN_RLIMIT_LOCKS 10
#define LIN_RLIMIT_SIGPENDING 11
#define LIN_RLIMIT_MSGQUEUE 12
#define LIN_RLIMIT_NICE 13
#define LIN_RLIMIT_RTPRIO 14
#define LIN_RLIMIT_RTTIME 15
#define LIN_RLIMIT_COUNT 16 /* resources above this are -EINVAL */

/* RLIM_INFINITY says "not enforced", which is true of everything this kernel
 * does not bound - it is not a claim that a bound exists. The numbers below
 * are the ones that DO exist; linux_abi.c static-asserts each against the
 * kernel constant it must stay in step with (window size, thread table). */
#define LIN_RLIM_INFINITY (~0ULL)
#define LIN_RLIMIT_NOFILE_VAL 8ULL                            /* LIN_FD_MAX */
#define LIN_RLIMIT_NPROC_VAL 24ULL                            /* NTHREADS */
#define LIN_RLIMIT_AS_VAL (64ULL * 4096ULL)                   /* V2_VPN_SLOTS * 4 KiB */
#define LIN_RLIMIT_CORE_VAL 0ULL                              /* no core dumps exist */
/* The break grows into the same window the code and stack live in, so the
 * data ceiling is that window. (It was 0 while growth was refused; keeping 0
 * after implementing growth would be the exact kind of stale lie this file is
 * written to avoid.) */
#define LIN_RLIMIT_DATA_VAL LIN_RLIMIT_AS_VAL
/* No stack auto-growth either; the ceiling is the whole user window, which is
 * the largest this thread's stack could ever become. */
#define LIN_RLIMIT_STACK_VAL LIN_RLIMIT_AS_VAL

/* Clock ids (asm-generic). Only the ones this personality can answer are
 * meaningful; see lin_abi_clock_ok. */
#define LIN_CLOCK_REALTIME 0
#define LIN_CLOCK_MONOTONIC 1
#define LIN_CLOCK_PROCESS_CPUTIME 2
#define LIN_CLOCK_THREAD_CPUTIME 3
#define LIN_CLOCK_MONOTONIC_RAW 4
#define LIN_CLOCK_REALTIME_COARSE 5
#define LIN_CLOCK_MONOTONIC_COARSE 6
#define LIN_CLOCK_BOOTTIME 7

/* rdtime frequency comes from the DTB (v2_tick_hz, timebase.c); the
 * 10 MHz constant below is only the host-test/default fallback. A
 * frequency invented here would make every timestamp confidently
 * wrong, which is worse than the -ENOSYS it replaces. */
#define LIN_TIMEBASE_HZ 10000000ULL
#define LIN_CLOCK_RES_NS (1000000000ULL / LIN_TIMEBASE_HZ) /* 100 ns per tick */

/* asm-generic/errno-base.h */
#define LIN_EPERM 1
#define LIN_ENOENT 2
#define LIN_EBADF 9
#define LIN_ENOMEM 12
#define LIN_EFAULT 14
#define LIN_EAGAIN 11
#define LIN_ESRCH 3
#define LIN_EINVAL 22
#define LIN_EMFILE 24
#define LIN_ERANGE 34
#define LIN_ENOSYS 38

/* struct utsname: six 65-byte NUL-terminated fields, in this order. The
 * layout is ABI (a binary indexes into it), so it is spelled out here rather
 * than borrowed from a host header the kernel does not have. */
#define LIN_UTS_FIELD_LEN 65
#define LIN_UTS_FIELDS 6
#define LIN_UTS_BYTES (LIN_UTS_FIELD_LEN * LIN_UTS_FIELDS) /* 390 */

/* What the fields say. sysname is "Linux" because that string is the ABI: a
 * program that branches on `sysname == "Linux"` must not be told otherwise.
 * release/version keep a Linux shape while naming this kernel, and machine is
 * the one field that must never lie: it selects the program's own code paths. */
#define LIN_UTS_SYSNAME "Linux"
#define LIN_UTS_NODENAME "moonlightos"
#define LIN_UTS_RELEASE "6.6.0-moonlightos"
#define LIN_UTS_VERSION "#1 SMP moonlightos"
#define LIN_UTS_MACHINE "riscv64"
#define LIN_UTS_DOMAIN "(none)"

#endif /* V2_LIN_ABI_NUMBERS_H */
