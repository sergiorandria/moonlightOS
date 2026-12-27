/* kernel/linux_abi.h - the Linux ABI personality: numbers and pure policy.
 *
 * WHY A PERSONALITY AT ALL. Every established microkernel answers the same
 * question differently, and the differences are instructive:
 *
 *   - seL4 runs Linux as a user-level *task* under a virtual machine
 *     (CamkES): the kernel stays 10 kloc and knows nothing about Linux; the
 *     price is a whole guest kernel per Linux workload.
 *   - L4/L4Linux makes the Linux kernel itself a user task ("Linux as a
 *     server"): drivers can run as separate tasks, and Linux syscalls become
 *     IPC into that server. Best fidelity, most machinery.
 *   - Zircon/Fuchsia (Starnix) keeps no Linux kernel at all: a userspace
 *     component implements the Linux ABI and a process's syscall traps are
 *     delivered to it. Cheapest steady-state cost, largest userspace surface.
 *
 * What they share is the only thing that really matters here: the *native*
 * syscall path is untouched for native code, and a thread's ABI is a
 * property of the thread, not of the machine. This file is the MoonlightOS
 * stage-1 answer in that spirit - a per-thread personality tag, translated
 * in the kernel today, with the table written so it can move behind a
 * userspace server (Starnix-style) without touching a single Linux program.
 *
 * WHY THE NATIVE PATH CANNOT GET SLOWER. The tag is consulted in exactly one
 * place: the `default` arm of the ecall dispatch, which native threads never
 * reach because V2 uses 0..9 and every one of them is handled above it. A
 * native syscall executes the same instructions it did before this file
 * existed; only a foreign a7 on a tagged thread pays the translator.
 *
 * The pure helpers below are static inline so tests/test_linux_abi.c drives
 * the SAME decision code the kernel runs, never a re-implementation.
 */
#ifndef V2_LINUX_ABI_H
#define V2_LINUX_ABI_H

#include <stdint.h>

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
#define LIN_SYS_BRK 214

/* ---- startup shim ---- */
#define LIN_SYS_SET_TID_ADDRESS 96  /* (tidptr) -> tid */
#define LIN_SYS_SET_ROBUST_LIST 99  /* (head, len) -> 0 */
#define LIN_SYS_RT_SIGACTION 134    /* (sig, act, old, sigsetsize) */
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
#define LIN_RLIMIT_NPROC_VAL 20ULL                            /* NTHREADS */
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

/* What the translator does with a number. UNKNOWN is the -ENOSYS case: an
 * unhandled syscall must be distinguishable from a handled one that failed. */
enum
{
    LIN_ACT_UNKNOWN = 0,
    LIN_ACT_WRITE,
    LIN_ACT_WRITEV,
    LIN_ACT_READ,
    LIN_ACT_CLOSE,
    LIN_ACT_OPENAT,
    LIN_ACT_GETCWD,
    LIN_ACT_EXIT,
    LIN_ACT_BRK,
    LIN_ACT_GETPID,
    LIN_ACT_GETTID,
    LIN_ACT_GETUID, /* getuid/geteuid/getgid/getegid: one uid exists, all 0 */
    LIN_ACT_SET_TID,
    LIN_ACT_ROBUST,
    LIN_ACT_SIGACTION,
    LIN_ACT_SIGPROCMASK,
    LIN_ACT_UNAME,
    LIN_ACT_MPROTECT,
    LIN_ACT_CLOCK_GETTIME,
    LIN_ACT_CLOCK_GETRES,
    LIN_ACT_YIELD,
    LIN_ACT_PRLIMIT,
    LIN_ACT_MMAP,
    LIN_ACT_MUNMAP,
};

/* Linux returns the error as a negative value in a0 (not a flag register). */
static inline int64_t lin_abi_err(int e)
{
    return -(int64_t)e;
}

static inline int lin_abi_action(uint64_t nr)
{
    switch (nr)
    {
    case LIN_SYS_WRITE:
        return LIN_ACT_WRITE;
    case LIN_SYS_WRITEV:
        return LIN_ACT_WRITEV;
    case LIN_SYS_READ:
        return LIN_ACT_READ;
    case LIN_SYS_CLOSE:
        return LIN_ACT_CLOSE;
    case LIN_SYS_OPENAT:
        return LIN_ACT_OPENAT;
    case LIN_SYS_GETCWD:
        return LIN_ACT_GETCWD;
    case LIN_SYS_EXIT:
    case LIN_SYS_EXIT_GROUP:
        return LIN_ACT_EXIT;
    case LIN_SYS_BRK:
        return LIN_ACT_BRK;
    case LIN_SYS_GETPID:
        return LIN_ACT_GETPID;
    case LIN_SYS_GETTID:
        return LIN_ACT_GETTID;
    case LIN_SYS_GETUID:
    case LIN_SYS_GETEUID:
    case LIN_SYS_GETGID:
    case LIN_SYS_GETEGID:
        return LIN_ACT_GETUID;
    case LIN_SYS_SET_TID_ADDRESS:
        return LIN_ACT_SET_TID;
    case LIN_SYS_SET_ROBUST_LIST:
        return LIN_ACT_ROBUST;
    case LIN_SYS_RT_SIGACTION:
        return LIN_ACT_SIGACTION;
    case LIN_SYS_RT_SIGPROCMASK:
        return LIN_ACT_SIGPROCMASK;
    case LIN_SYS_UNAME:
        return LIN_ACT_UNAME;
    case LIN_SYS_MPROTECT:
        return LIN_ACT_MPROTECT;
    case LIN_SYS_CLOCK_GETTIME:
        return LIN_ACT_CLOCK_GETTIME;
    case LIN_SYS_CLOCK_GETRES:
        return LIN_ACT_CLOCK_GETRES;
    case LIN_SYS_SCHED_YIELD:
        return LIN_ACT_YIELD;
    case LIN_SYS_PRLIMIT64:
        return LIN_ACT_PRLIMIT;
    case LIN_SYS_MMAP:
        return LIN_ACT_MMAP;
    case LIN_SYS_MUNMAP:
        return LIN_ACT_MUNMAP;
    default:
        return LIN_ACT_UNKNOWN;
    }
}

/* A V2 syscall number is 0..9. A Linux number that landed in that range would
 * shadow a native call for every tagged thread - the one way this personality
 * could leak into the native ABI. The test asserts none does, and this helper
 * is what it asserts with. */
static inline int lin_abi_shadows_native(uint64_t nr)
{
    return nr <= 9u;
}

static inline int lin_abi_write_fd_ok(uint64_t fd)
{
    return fd == (uint64_t)LINUX_FD_STDOUT || fd == (uint64_t)LINUX_FD_STDERR;
}

/* The stage-1 namespace, as pure policy: a path names one of two character
 * devices or nothing at all. "/dev/null" discards writes and reads EOF;
 * "/dev/zero" writes zeros and discards input, like Linux. Both are the two
 * nodes programs actually open when they only want a sink or a source, so a
 * program can be built, tested and run here without a filesystem. */
static inline int lin_abi_dev_of(const char *path)
{
    static const char nul[] = "/dev/null";
    static const char zero[] = "/dev/zero";
    unsigned i = 0;
    while (nul[i] != '\0' && path[i] == nul[i]) /* bound: sizeof nul */
        i++;
    if (nul[i] == '\0' && path[i] == '\0')
        return LIN_FD_NULL;
    i = 0;
    while (zero[i] != '\0' && path[i] == zero[i]) /* bound: sizeof zero */
        i++;
    if (zero[i] == '\0' && path[i] == '\0')
        return LIN_FD_ZERO;
    return LIN_FD_FREE;
}

/* Is this mmap request one this personality can honour?
 *
 * Anonymous + private is the libc-allocator/thread-stack case, and the only
 * one that can be backed by frames with no filesystem behind them. The
 * protection must be R and/or W but never X (W^X: the caps model grants
 * execute only through an image's own segments), the offset must be 0
 * (there is no file to offset into) and MAP_FIXED is refused because honouring
 * it would let a program place a mapping over the kernel's own choice and
 * break the contiguity the window has to keep. */
static inline int lin_abi_mmap_ok(uint64_t flags, uint64_t prot, uint64_t fd, uint64_t off)
{
    if ((flags & (LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS)) != (LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS))
        return 0;
    if (flags & ~(LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS))
        return 0; /* no MAP_FIXED, no MAP_SHARED, no MAP_POPULATE */
    if ((prot & ~(LIN_PROT_READ | LIN_PROT_WRITE)) != 0 || (prot & (LIN_PROT_READ | LIN_PROT_WRITE)) == 0)
        return 0; /* no PROT_EXEC, and a mapping nobody can touch is a bug */
    if (fd != ~0ULL)
        return 0; /* MAP_ANONYMOUS still passes fd = -1 */
    if (off != 0)
        return 0;
    return 1;
}

/* Names for the numbers a porting effort actually trips over, for the
 * one-shot "unimplemented syscall" line. A bare number makes the reader grep
 * an asm-generic table; the name says what the program lost ("mmap" in the
 * log is a libc allocator falling back, "ioctl" is an isatty probe). Numbers
 * this kernel does translate are absent on purpose - they never print. */
static inline const char *lin_abi_syscall_name(uint64_t nr)
{
    switch (nr)
    {
    case 29:
        return "ioctl";
    case 62:
        return "lseek";
    case 65:
        return "readv";
    case 78:
        return "readlinkat";
    case 79:
        return "newfstatat";
    case 80:
        return "fstat";
    case 93:
        return "exit";
    case 98:
        return "futex";
    case 113:
        return "clock_gettime";
    case 129:
        return "kill";
    case 131:
        return "tgkill";
    case 160:
        return "uname";
    case 215:
        return "munmap";
    case 216:
        return "mremap";
    case 222:
        return "mmap";
    case 226:
        return "mprotect";
    case 233:
        return "madvise";
    case 261:
        return "prlimit64";
    case 278:
        return "getrandom";
    case 96:
        return "set_tid_address";
    default:
        return "";
    }
}

/* writev's iovec count: Linux refuses a count above IOV_MAX, and so do we,
 * because the array is copied into a fixed kernel buffer. */
static inline int lin_abi_iovcnt_ok(uint64_t n)
{
    return n <= (uint64_t)LIN_IOV_MAX;
}

/* Bytes this call will actually print: the caller's count, capped. */
static inline unsigned int lin_abi_write_len(uint64_t len)
{
    if (len > (uint64_t)LINUX_WRITE_MAX)
        len = (uint64_t)LINUX_WRITE_MAX;
    return (unsigned int)len;
}

/* utsname has no short form on Linux: all six fields are copied, so a buffer
 * that cannot hold them is -EINVAL instead of a partial write. */
static inline int lin_abi_utsname_len_ok(unsigned long len)
{
    return len >= (unsigned long)LIN_UTS_BYTES;
}

/* Signal *delivery* does not exist in stage 1, so rt_sigaction can only be
 * honest about the two states that need no delivery: SIG_DFL and SIG_IGN.
 * With no signal ever raised they are indistinguishable from what the program
 * asked for, so they succeed. A real handler pointer means the program is
 * about to depend on being called - which cannot happen - so it is -ENOSYS,
 * and the program learns that instead of installing a handler that never
 * fires. (glibc and musl both tolerate the failure; they just do without.) */
#define LIN_SIG_DFL 0
#define LIN_SIG_IGN 1
static inline int lin_abi_sigaction_ok(uint64_t handler)
{
    return handler == (uint64_t)LIN_SIG_DFL || handler == (uint64_t)LIN_SIG_IGN;
}

/* Which clocks can be answered. The MONOTONIC family is real: it is the same
 * counter the scheduler ticks on, so it advances at the rate the kernel
 * believes time passes. BOOTTIME is monotonic here (there is no suspend, so
 * the two cannot diverge). REALTIME is refused - no RTC, no epoch, and a
 * timestamp that claims to know the date when it does not is the kind of lie
 * a program acts on (certificate validity, file times, ordering across
 * machines). CPU-time clocks need per-thread accounting that does not exist. */
static inline int lin_abi_clock_ok(uint64_t id)
{
    return id == (uint64_t)LIN_CLOCK_MONOTONIC || id == (uint64_t)LIN_CLOCK_MONOTONIC_RAW ||
           id == (uint64_t)LIN_CLOCK_MONOTONIC_COARSE || id == (uint64_t)LIN_CLOCK_BOOTTIME;
}

/* The limit table. Returns 0 for a resource this personality does not model
 * (-EINVAL), 1 otherwise with both fields filled. Soft and hard are always
 * equal: there is no privileged process that could raise one. */
static inline int lin_abi_rlimit(uint64_t res, uint64_t *soft, uint64_t *hard)
{
    uint64_t v;
    switch (res)
    {
    case LIN_RLIMIT_NOFILE:
        v = LIN_RLIMIT_NOFILE_VAL;
        break;
    case LIN_RLIMIT_NPROC:
        v = LIN_RLIMIT_NPROC_VAL;
        break;
    case LIN_RLIMIT_AS:
        v = LIN_RLIMIT_AS_VAL;
        break;
    case LIN_RLIMIT_CORE:
        v = LIN_RLIMIT_CORE_VAL;
        break;
    case LIN_RLIMIT_DATA:
        v = LIN_RLIMIT_DATA_VAL;
        break;
    case LIN_RLIMIT_STACK:
        v = LIN_RLIMIT_STACK_VAL;
        break;
    case LIN_RLIMIT_CPU:
    case LIN_RLIMIT_FSIZE:
    case LIN_RLIMIT_RSS:
    case LIN_RLIMIT_MEMLOCK:
    case LIN_RLIMIT_LOCKS:
    case LIN_RLIMIT_SIGPENDING:
    case LIN_RLIMIT_MSGQUEUE:
    case LIN_RLIMIT_NICE:
    case LIN_RLIMIT_RTPRIO:
    case LIN_RLIMIT_RTTIME:
        v = LIN_RLIM_INFINITY; /* known resource, but nothing here enforces it */
        break;
    default:
        return 0;
    }
    *soft = v;
    *hard = v;
    return 1;
}

/* rdtime() ticks -> struct timespec. Split out so the KAT pins the arithmetic
 * (a wrong divisor makes every timestamp silently wrong, and no return code
 * would show it). */
static inline uint64_t lin_tv_sec_hz(uint64_t ticks, uint64_t hz)
{
    return hz != 0 ? ticks / hz : ticks / LIN_TIMEBASE_HZ;
}

static inline uint64_t lin_tv_nsec_hz(uint64_t ticks, uint64_t hz)
{
    if (hz == 0)
        hz = LIN_TIMEBASE_HZ;
    return (ticks % hz) * (1000000000ULL / hz);
}

static inline uint64_t lin_tv_sec(uint64_t ticks)
{
    return lin_tv_sec_hz(ticks, LIN_TIMEBASE_HZ);
}

static inline uint64_t lin_tv_nsec(uint64_t ticks)
{
    return lin_tv_nsec_hz(ticks, LIN_TIMEBASE_HZ);
}

/* Where a Linux image is placed in the child's address space. A native rv64
 * toolchain links user programs with the medlow code model, which can only
 * name addresses below 2 GiB; this kernel's window starts at V2_U_END, which
 * is above that. So a Linux image is slid to this base and its own
 * position-independent relocations (static PIE) do the rest - an ET_EXEC
 * image cannot be slid and is refused by the loader. linux_abi.c
 * static-asserts that this IS V2_U_END, because a base the loader and the
 * brk/range helpers disagree about would produce mappings nobody can reach. */
#define LINUX_IMAGE_BASE 0x80800000UL

/* Pages of the image window reserved for the Linux stack, at the TOP of the
 * window (vpn V2_VPN_SLOTS - LIN_STACK_PAGES .. V2_VPN_SLOTS).
 *
 * A native compartment is entered with sp at its one wired stack page and
 * never needs more. A libc is not: musl's __init_tls/TCB setup alone touches
 * ~7.7 KiB BELOW the initial sp, so a 4 KiB stack turns startup into a store
 * fault that kills the process before main() - with no libc-side symptom
 * (the kernel's fault line is the only evidence). Four pages = 16 KiB leaves
 * the startup cost and an ordinary program's frames. It cannot be larger by
 * preference: the window is a hard budget (V2_VPN_SLOTS pages shared by the
 * image, the heap and this stack), and brk refuses to take a mapped page. */
#define LIN_STACK_PAGES 4UL

/* ---- the Linux initial stack (what a libc's _start expects) -------------
 * Linux starts a process with one meaningful register: sp. The memory it
 * points at is
 *
 *     argc
 *     argv[0..argc-1], NULL
 *     envp[0..n-1], NULL
 *     { a_type, a_val } ... AT_NULL
 *
 * musl and glibc read argc/argv, then scan auxv for AT_PHDR/AT_PHNUM/
 * AT_PHENT to locate PT_TLS and set up thread-local storage. Without those
 * three a statically linked program dies before main() - which is why the
 * layout is part of the ABI surface and is pinned by tests/test_linux_abi.c
 * rather than left to whichever C code happens to run first.
 *
 * The builder is pure: it fills a kernel buffer, and the kernel copies the
 * used bytes into the child's stack page with one bounded byte copy (the
 * child's stack is a U page, so it can only be written under its own satp).
 */
#define LIN_AT_NULL 0
#define LIN_AT_PHDR 3
#define LIN_AT_PHENT 4
#define LIN_AT_PHNUM 5
#define LIN_AT_PAGESZ 6
#define LIN_AT_ENTRY 9
#define LIN_AT_UID 11
#define LIN_AT_EUID 12
#define LIN_AT_GID 13
#define LIN_AT_EGID 14
#define LIN_AT_CLKTCK 17
#define LIN_AT_SECURE 23
#define LIN_AT_EXECFN 31

/* AT_HWCAP is deliberately absent: 0 would claim "no extensions", and a
 * fabricated nonzero set would claim ones this kernel does not guarantee. */
#define LIN_AUXV_PAIRS 13 /* phdr, phent, phnum, pagesz, entry, uid, euid, gid, egid, clktck, secure, execfn, null */
#define LIN_STACK_ALIGN 16UL
/* A program name this long is longer than any initrd entry name; longer
 * names are truncated instead of overflowing the builder's buffer. */
#define LIN_PROG_NAME_MAX 32
#define LIN_STARTUP_BUF (LIN_PROG_NAME_MAX + LIN_AUXV_PAIRS * 16UL + 8UL + 8UL + 8UL + 8UL + 16UL)

typedef struct {
    uint64_t phdr; /* 0 = no AT_PHDR (no PT_LOAD covers the phdr table) */
    uint64_t phent;
    uint64_t phnum;
    uint64_t entry;
} lin_startup_t;

/* Write u64 at byte offset `off` of the buffer; `limit` keeps every store
 * inside the caller's array (the builder must not be able to overflow the
 * kernel buffer even if a size constant is edited badly). */
static inline void lin_st_put64(uint8_t *buf, unsigned long off, uint64_t v, unsigned long limit)
{
    unsigned long i;
    if (off > limit || limit - off < 8)
        return;
    for (i = 0; i < 8; i++) /* bound: one word */
        buf[off + i] = (uint8_t)(v >> (8u * i));
}

/* Build the initial stack in `buf` (>= LIN_STARTUP_BUF bytes) for a process
 * whose stack top is `sp_top`, and return the sp to enter with (0 on any
 * inconsistency: a builder that cannot place the frame must not hand back a
 * pointer into half-written memory).
 *
 * `prog` becomes argv[0] and AT_EXECFN. There is no environment: this kernel
 * has no environ to inherit, and inventing one would be a lie the program
 * then acts on. */
static inline uint64_t lin_build_startup_stack(uint8_t *buf, unsigned long size, uint64_t sp_top,
                                               const char *prog, const lin_startup_t *in)
{
    unsigned long off, n, i, aux;
    uint64_t argv0, a[LIN_AUXV_PAIRS][2];

    if (!buf || !prog || !in || size < LIN_STARTUP_BUF || sp_top < size)
        return 0;
    /* Address of byte `o` in the buffer, given the buffer ends at sp_top. */
#define LIN_ST_VA(o) (sp_top - (size - (unsigned long)(o)))

    off = size;
    /* argv[0] string at the very top, NUL-terminated and truncated. */
    for (n = 0; prog[n] && n < LIN_PROG_NAME_MAX - 1UL; n++)
        ;
    off -= n + 1;
    for (i = 0; i < n; i++) /* bound: LIN_PROG_NAME_MAX */
        buf[off + i] = (uint8_t)prog[i];
    buf[off + n] = 0;
    argv0 = LIN_ST_VA(off);

    /* 16-byte alignment from here down: auxv pairs (16 B), envp NULL (8 B)
     * and argv (16 B) add up to a multiple of 16, so aligning once keeps sp
     * 16-byte aligned, which the riscv ABI requires at _start. */
    off &= ~(LIN_STACK_ALIGN - 1UL);

    aux = 0;
    if (in->phdr != 0)
    {
        a[aux][0] = LIN_AT_PHDR;
        a[aux][1] = in->phdr;
        aux++;
        a[aux][0] = LIN_AT_PHENT;
        a[aux][1] = in->phent;
        aux++;
        a[aux][0] = LIN_AT_PHNUM;
        a[aux][1] = in->phnum;
        aux++;
    }
    a[aux][0] = LIN_AT_PAGESZ;
    a[aux][1] = 4096;
    aux++;
    a[aux][0] = LIN_AT_ENTRY;
    a[aux][1] = in->entry;
    aux++;
    a[aux][0] = LIN_AT_UID;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_EUID;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_GID;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_EGID;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_CLKTCK;
    a[aux][1] = 100; /* USER_HZ: libc times() convention, not kernel tick */
    aux++;
    a[aux][0] = LIN_AT_SECURE;
    a[aux][1] = 0;
    aux++;
    a[aux][0] = LIN_AT_EXECFN;
    a[aux][1] = argv0;
    aux++;
    a[aux][0] = LIN_AT_NULL;
    a[aux][1] = 0;
    aux++;

    off -= aux * 16UL;
    for (i = 0; i < aux; i++) /* bound: LIN_AUXV_PAIRS */
    {
        lin_st_put64(buf, off + i * 16UL, a[i][0], size);
        lin_st_put64(buf, off + i * 16UL + 8UL, a[i][1], size);
    }

    off -= 8; /* envp terminator: NULL */
    lin_st_put64(buf, off, 0, size);

    off -= 16; /* argv: { argv0, NULL } */
    lin_st_put64(buf, off, argv0, size);
    lin_st_put64(buf, off + 8, 0, size);

    off -= 8; /* argc */
    lin_st_put64(buf, off, 1, size);

    /* Not reachable with the constants above, but a builder that returned a
     * pointer outside its own buffer would be the worst kind of quiet bug. */
    if ((off & (LIN_STACK_ALIGN - 1UL)) != 0 || off == 0)
        return 0;
    return LIN_ST_VA(off);
#undef LIN_ST_VA
}

/* Bytes the builder actually used, for the kernel's copy. Counting from sp
 * up to sp_top is exact and needs no second pass over the layout. */
static inline unsigned long lin_startup_used(uint64_t sp_top, uint64_t sp)
{
    if (sp == 0 || sp > sp_top)
        return 0;
    return (unsigned long)(sp_top - sp);
}

/* brk semantics, exactly as Linux defines them for a program that has no
 * growable heap yet:
 *   req == 0            -> report the current break
 *   req <= current      -> shrink (always allowed, no memory to free)
 *   req <= limit        -> grow
 *   req >  limit        -> FAIL, which Linux reports by returning the OLD
 *                          break (the caller must compare, not read errno)
 * `limit` is the highest break the loader mapped; stage 1 passes `current`,
 * so every grow attempt is refused honestly instead of handing back an
 * address that would fault on first store. */
/* ---- The translator (kernel/linux_abi.c) -------------------------------
 * Declared here so the trap hook needs one include. The personality itself is
 * threads[].personality (kernel/kinternal.h), which the spawn path sets; the
 * host test only exercises the pure helpers above and never links these. */
int linux_abi_active(int tid);   /* is this thread a Linux program? */
int linux_abi_dispatch(int tid); /* translate one trapped syscall; 1 = consumed */
/* Build the child's initial stack (argc/argv/envp/auxv) from an initrd ELF
 * and point its sp at it. Returns 1 on success, 0 when the stack cannot be
 * laid out (the child then starts with a bare sp, which is what every
 * native compartment gets). Called by LINUX_SPAWN only: a native thread has
 * no reason to pay for an auxv it will never read.
 *
 * `image_base` is the base the image was ACTUALLY loaded at, because AT_PHDR
 * must name the phdrs in the child's own address space: 0 for an ET_EXEC
 * (loaded in place, as its link-time addresses demand) and LINUX_IMAGE_BASE
 * for an ET_DYN static PIE (slid above the native frame window). Passing the
 * PIE base for an ET_EXEC names an phdr address the program cannot read. */
int linux_abi_prepare_startup(int tid, const uint8_t *elf, uint32_t elf_size, const char *prog,
                              uint64_t image_base);

static inline unsigned long lin_abi_brk(unsigned long current, unsigned long req, unsigned long limit)
{
    if (req == 0)
        return current;
    if (req <= current)
        return req;
    if (req > limit)
        return current;
    return req;
}

#endif /* V2_LINUX_ABI_H */
