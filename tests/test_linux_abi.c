/*
 * test_linux_abi.c - KATs for the Linux ABI personality (kernel/linux_abi.h).
 *
 * The translator's *decisions* are the contract, not just its happy path:
 * which numbers it claims, that it can never shadow a V2 syscall, that an
 * unclaimed number is -ENOSYS (so real programs can probe for features), that
 * only fd 1/2 write, that the write count is capped (a short write is legal
 * on Linux), and that brk never hands back an address with no mapping behind
 * it. The real header is compiled here - never a copy.
 */
#include <stdio.h>
#include <string.h>

#include "../kernel/linux_abi.h"
#include "../userspace/include/services/linux_uapi.h"

#define CHECK(c)                                        \
    do                                                  \
    {                                                   \
        if (!(c))                                       \
        {                                               \
            printf("FAIL line %d: %s\n", __LINE__, #c); \
            return 1;                                   \
        }                                               \
    } while (0)

/* The kernel and userspace copies of the ABI live in two files because the
 * kernel cannot include a userspace path. This is the pin: editing one side
 * alone fails the build, not a Linux program at runtime. */
_Static_assert(LIN_SYS_WRITE == 64, "Linux rv64 write is 64");
/* writev is the number musl's stdio flushes with; getting it wrong loses all
 * buffered output with no error the program can see. */
_Static_assert(LIN_SYS_WRITEV == 66, "asm-generic writev is 66");
_Static_assert(LIN_IOV_MAX == 8, "iovec bound is the translator's fixed array");
_Static_assert(LIN_IOV_BYTES == 128, "iovec array is 8 x (base, len)");
_Static_assert(LIN_SYS_EXIT == 93, "Linux rv64 exit is 93");
_Static_assert(LIN_SYS_EXIT_GROUP == 94, "Linux rv64 exit_group is 94");
_Static_assert(LIN_SYS_GETPID == 172, "Linux rv64 getpid is 172");
_Static_assert(LIN_SYS_GETTID == 178, "Linux rv64 gettid is 178");
_Static_assert(LIN_SYS_GETUID == 174, "Linux rv64 getuid is 174");
_Static_assert(LIN_SYS_BRK == 214, "Linux rv64 brk is 214");
_Static_assert(LIN_SYS_GETEUID == 175 && LIN_SYS_GETGID == 176 && LIN_SYS_GETEGID == 177,
               "asm-generic gid/euid numbers");
/* Startup shim numbers: a binary hard-codes these, so a typo here is a
 * program that calls the wrong thing before main() ever runs. */
_Static_assert(LIN_SYS_SET_TID_ADDRESS == 96, "set_tid_address is 96");
_Static_assert(LIN_SYS_SET_ROBUST_LIST == 99, "set_robust_list is 99");
_Static_assert(LIN_SYS_RT_SIGACTION == 134, "rt_sigaction is 134");
_Static_assert(LIN_SYS_RT_SIGPROCMASK == 135, "rt_sigprocmask is 135");
_Static_assert(LIN_SYS_UNAME == 160, "uname is 160");
_Static_assert(LIN_SYS_MPROTECT == 226, "mprotect is 226");
_Static_assert(LIN_SYS_CLOCK_GETTIME == 113 && LIN_SYS_CLOCK_GETRES == 114,
               "rv64 clock_gettime/clock_getres");
_Static_assert(LIN_SYS_SCHED_YIELD == 124, "rv64 sched_yield");
_Static_assert(LIN_SYS_PRLIMIT64 == 261, "rv64 prlimit64");
_Static_assert(LIN_SYS_MMAP == 222 && LIN_SYS_MUNMAP == 215, "rv64 mmap/munmap");
_Static_assert(LIN_SYS_READ == 63 && LIN_SYS_CLOSE == 57, "rv64 read/close");
_Static_assert(LIN_SYS_OPENAT == 56 && LIN_SYS_GETCWD == 17, "rv64 openat/getcwd");
_Static_assert(LIN_FD_MAX == (int)LIN_RLIMIT_NOFILE_VAL, "the fd table is the rlimit");
/* The flag/protection values are ABI: a program passes them, so a typo here
 * would silently accept something the kernel then refuses to honour. */
_Static_assert(LIN_PROT_READ == 1 && LIN_PROT_WRITE == 2, "PROT_READ/WRITE");
_Static_assert(LIN_MAP_PRIVATE == 2 && LIN_MAP_ANONYMOUS == 32 && LIN_MAP_FIXED == 16,
               "MAP_PRIVATE/ANONYMOUS/FIXED");
_Static_assert(LIN_EPERM == 1, "EPERM is 1");
_Static_assert(LIN_RLIMIT_NOFILE == 7 && LIN_RLIMIT_NPROC == 6 && LIN_RLIMIT_AS == 9 &&
                   LIN_RLIMIT_CORE == 4 && LIN_RLIMIT_DATA == 2 && LIN_RLIMIT_STACK == 3,
               "asm-generic rlimit resource numbers");
_Static_assert(LIN_RLIMIT_NOFILE_VAL == 8ULL, "the fd table has 8 slots");
_Static_assert(LIN_RLIMIT_AS_VAL == 262144ULL, "user window is 64 pages");
_Static_assert(LIN_RLIMIT_STACK_VAL == LIN_RLIMIT_AS_VAL, "no stack outgrows the window");
_Static_assert(LIN_TIMEBASE_HZ == 10000000ULL, "timebase is the one TICK_DELTA assumes");
_Static_assert(LIN_CLOCK_RES_NS == 100ULL, "10 MHz -> 100 ns resolution");
_Static_assert(LIN_EBADF == 9 && LIN_ENOMEM == 12 && LIN_EINVAL == 22 && LIN_ENOSYS == 38,
               "asm-generic errno values");
_Static_assert(LIN_UTS_FIELD_LEN == 65 && LIN_UTS_FIELDS == 6 && LIN_UTS_BYTES == 390,
               "struct utsname is 6 x 65 bytes");
_Static_assert(sizeof(LIN_UTS_SYSNAME) <= LIN_UTS_FIELD_LEN, "sysname fits its field");
_Static_assert(sizeof(LIN_UTS_NODENAME) <= LIN_UTS_FIELD_LEN, "nodename fits its field");
_Static_assert(sizeof(LIN_UTS_RELEASE) <= LIN_UTS_FIELD_LEN, "release fits its field");
_Static_assert(sizeof(LIN_UTS_VERSION) <= LIN_UTS_FIELD_LEN, "version fits its field");
_Static_assert(sizeof(LIN_UTS_MACHINE) <= LIN_UTS_FIELD_LEN, "machine fits its field");
_Static_assert(sizeof(LIN_UTS_DOMAIN) <= LIN_UTS_FIELD_LEN, "domain fits its field");

int main(void)
{
    /* Every number the translator claims maps to its action, and exit_group
     * shares the exit path (a threaded program uses either). */
    CHECK(lin_abi_action(64) == LIN_ACT_WRITE);
    CHECK(lin_abi_action(66) == LIN_ACT_WRITEV);

    /* writev's iovec count: zero is legal (writes nothing), the bound is
     * IOV_MAX, and anything above it is refused rather than truncated - the
     * kernel copies the array into a fixed buffer. */
    CHECK(lin_abi_iovcnt_ok(0));
    CHECK(lin_abi_iovcnt_ok(1));
    CHECK(lin_abi_iovcnt_ok(LIN_IOV_MAX));
    CHECK(!lin_abi_iovcnt_ok(LIN_IOV_MAX + 1));
    CHECK(!lin_abi_iovcnt_ok(0xFFFFFFFFFFFFFFFFULL));
    CHECK(lin_abi_action(93) == LIN_ACT_EXIT);
    CHECK(lin_abi_action(94) == LIN_ACT_EXIT);
    CHECK(lin_abi_action(214) == LIN_ACT_BRK);
    CHECK(lin_abi_action(172) == LIN_ACT_GETPID);
    CHECK(lin_abi_action(178) == LIN_ACT_GETTID);
    CHECK(lin_abi_action(174) == LIN_ACT_GETUID);
    CHECK(lin_abi_action(175) == LIN_ACT_GETUID);
    CHECK(lin_abi_action(176) == LIN_ACT_GETUID);
    CHECK(lin_abi_action(177) == LIN_ACT_GETUID);
    CHECK(lin_abi_action(96) == LIN_ACT_SET_TID);
    CHECK(lin_abi_action(99) == LIN_ACT_ROBUST);
    CHECK(lin_abi_action(134) == LIN_ACT_SIGACTION);
    CHECK(lin_abi_action(135) == LIN_ACT_SIGPROCMASK);
    CHECK(lin_abi_action(160) == LIN_ACT_UNAME);
    CHECK(lin_abi_action(226) == LIN_ACT_MPROTECT);
    CHECK(lin_abi_action(113) == LIN_ACT_CLOCK_GETTIME);
    CHECK(lin_abi_action(114) == LIN_ACT_CLOCK_GETRES);
    CHECK(lin_abi_action(124) == LIN_ACT_YIELD);
    CHECK(lin_abi_action(261) == LIN_ACT_PRLIMIT);
    CHECK(lin_abi_action(222) == LIN_ACT_MMAP);
    CHECK(lin_abi_action(215) == LIN_ACT_MUNMAP);

    /* mmap: only the anonymous-private RW shape a libc allocator uses is
     * honoured. Everything else is refused rather than approximated - a
     * program that asked for a file mapping or PROT_EXEC must find out. */
    CHECK(lin_abi_mmap_ok(LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS, LIN_PROT_READ | LIN_PROT_WRITE, ~0ULL, 0));
    CHECK(lin_abi_mmap_ok(LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS, LIN_PROT_READ, ~0ULL, 0));
    CHECK(!lin_abi_mmap_ok(LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS, 0, ~0ULL, 0));        /* no access */
    CHECK(!lin_abi_mmap_ok(LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS, 4, ~0ULL, 0));        /* PROT_EXEC */
    CHECK(!lin_abi_mmap_ok(LIN_MAP_PRIVATE, LIN_PROT_READ, ~0ULL, 0));                /* not anonymous */
    CHECK(!lin_abi_mmap_ok(1, LIN_PROT_READ, ~0ULL, 0));                              /* MAP_SHARED */
    CHECK(!lin_abi_mmap_ok(LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS | LIN_MAP_FIXED, LIN_PROT_READ, ~0ULL, 0));
    CHECK(!lin_abi_mmap_ok(LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS, LIN_PROT_READ, 3, 0)); /* fd is a file */
    CHECK(!lin_abi_mmap_ok(LIN_MAP_PRIVATE | LIN_MAP_ANONYMOUS, LIN_PROT_READ, ~0ULL, 4096));

    /* Limits: a value is reported only when the kernel really has one, and
     * RLIM_INFINITY means "not enforced" - never a bound invented to look
     * like Linux. Anything above the resource table is -EINVAL. */
    {
        uint64_t soft, hard;
        CHECK(lin_abi_rlimit(LIN_RLIMIT_NOFILE, &soft, &hard) && soft == 8 && hard == 8);
        CHECK(lin_abi_rlimit(LIN_RLIMIT_NPROC, &soft, &hard) && soft == LIN_RLIMIT_NPROC_VAL &&
              hard == LIN_RLIMIT_NPROC_VAL);
        CHECK(lin_abi_rlimit(LIN_RLIMIT_AS, &soft, &hard) && soft == 262144 && hard == soft);
        CHECK(lin_abi_rlimit(LIN_RLIMIT_CORE, &soft, &hard) && soft == 0 && hard == 0);
        CHECK(lin_abi_rlimit(LIN_RLIMIT_DATA, &soft, &hard) && soft == 262144 && hard == soft);
        CHECK(lin_abi_rlimit(LIN_RLIMIT_STACK, &soft, &hard) && soft == 262144);
        CHECK(lin_abi_rlimit(LIN_RLIMIT_CPU, &soft, &hard) && soft == LIN_RLIM_INFINITY);
        CHECK(lin_abi_rlimit(LIN_RLIMIT_RSS, &soft, &hard) && hard == LIN_RLIM_INFINITY);
        CHECK(!lin_abi_rlimit(LIN_RLIMIT_COUNT, &soft, &hard));
        CHECK(!lin_abi_rlimit(0xFFFFFFFFFFFFFFFFULL, &soft, &hard));
    }

    /* Clocks: MONOTONIC family from rdtime, REALTIME/COARSE from the
     * Goldfish RTC when the DTB provides one (dispatch still refuses
     * -ENOSYS when absent), CPU-time from per-thread run ticks. */
    CHECK(lin_abi_clock_ok(LIN_CLOCK_MONOTONIC));
    CHECK(lin_abi_clock_ok(LIN_CLOCK_MONOTONIC_RAW));
    CHECK(lin_abi_clock_ok(LIN_CLOCK_MONOTONIC_COARSE));
    CHECK(lin_abi_clock_ok(LIN_CLOCK_BOOTTIME));
    CHECK(lin_abi_clock_ok(LIN_CLOCK_REALTIME));
    CHECK(lin_abi_clock_ok(LIN_CLOCK_REALTIME_COARSE));
    CHECK(lin_abi_clock_ok(LIN_CLOCK_PROCESS_CPUTIME));
    CHECK(lin_abi_clock_ok(LIN_CLOCK_THREAD_CPUTIME));
    CHECK(!lin_abi_clock_ok(99));

    /* Signal defaults: terminate/stop sets and the valid range (handler
     * delivery itself is pinned end-to-end by the QEMU native program). */
    CHECK(lin_sig_valid(1) && lin_sig_valid(64) && !lin_sig_valid(0) && !lin_sig_valid(65));
    CHECK(lin_sig_default_term(9) && lin_sig_default_term(15) && lin_sig_default_term(11));
    CHECK(!lin_sig_default_term(18) && !lin_sig_default_term(20) && !lin_sig_default_term(17));
    CHECK(lin_sig_default_stop(19) && lin_sig_default_stop(20) && lin_sig_default_stop(21) &&
          lin_sig_default_stop(22) && !lin_sig_default_stop(18));

    /* rdtime -> timespec: the divisor is the whole contract. A wrong one
     * yields a plausible timestamp that no program can detect, so it is
     * pinned exactly, including the sub-second remainder. */
    CHECK(lin_tv_sec(0) == 0 && lin_tv_nsec(0) == 0);
    CHECK(lin_tv_sec(LIN_TIMEBASE_HZ) == 1 && lin_tv_nsec(LIN_TIMEBASE_HZ) == 0);
    CHECK(lin_tv_sec(LIN_TIMEBASE_HZ + 1) == 1 && lin_tv_nsec(LIN_TIMEBASE_HZ + 1) == 100);
    CHECK(lin_tv_sec(LIN_TIMEBASE_HZ - 1) == 0 &&
          lin_tv_nsec(LIN_TIMEBASE_HZ - 1) == 999999900ULL);
    {
        /* 100 ms of ticks (one scheduler tick) and a day: nsec must stay a
         * valid field, and a day of ticks must not overflow the split. */
        uint64_t tick = 1000000ULL; /* TICK_DELTA: 100 ms @ 10 MHz (kinternal.h) */
        CHECK(tick == LIN_TIMEBASE_HZ / 10ULL);
        CHECK(lin_tv_nsec(tick) == 100000000ULL);
        CHECK(lin_tv_sec(LIN_TIMEBASE_HZ * 86400ULL) == 86400);
        CHECK(lin_tv_nsec(LIN_TIMEBASE_HZ * 86400ULL) == 0);
    }

    /* Stage-1 descriptors: a closed slot is zero, stdio is the first three,
     * and the only paths in the namespace are the two character devices. A
     * path outside it must resolve to "nothing", never to a device by
     * prefix: "/dev/nul" is not "/dev/null". */
    CHECK(LIN_FD_FREE == 0 && LIN_STDIO_MAX == 3 && LIN_FD_MAX == 8);
    CHECK(lin_abi_action(LIN_SYS_READ) == LIN_ACT_READ);
    CHECK(lin_abi_action(LIN_SYS_CLOSE) == LIN_ACT_CLOSE);
    CHECK(lin_abi_action(LIN_SYS_OPENAT) == LIN_ACT_OPENAT);
    CHECK(lin_abi_action(LIN_SYS_GETCWD) == LIN_ACT_GETCWD);
    CHECK(lin_abi_dev_of("/dev/null") == LIN_FD_NULL);
    CHECK(lin_abi_dev_of("/dev/zero") == LIN_FD_ZERO);
    CHECK(lin_abi_dev_of("/dev/nul") == LIN_FD_FREE);
    CHECK(lin_abi_dev_of("/dev/nullx") == LIN_FD_FREE);
    CHECK(lin_abi_dev_of("/dev/zero/") == LIN_FD_FREE);
    CHECK(lin_abi_dev_of("/dev") == LIN_FD_FREE);
    CHECK(lin_abi_dev_of("") == LIN_FD_FREE);
    CHECK(lin_abi_dev_of("/dev/console") == LIN_FD_FREE);
    /* Translated numbers never print in the "unimplemented" line. */
    CHECK(lin_abi_syscall_name(LIN_SYS_READ)[0] == '\0');
    CHECK(lin_abi_syscall_name(LIN_SYS_CLOSE)[0] == '\0');
    CHECK(lin_abi_syscall_name(80)[0] == 'f'); /* fstat still reports */

    /* getrandom(278) is translated (vault ENTROPY_REQ via the resumable
     * translator path); genuinely unhandled numbers stay -ENOSYS. */
    CHECK(lin_abi_action(278) == LIN_ACT_GETRANDOM);
    CHECK(lin_abi_action(LIN_SYS_KILL) == LIN_ACT_KILL);
    CHECK(lin_abi_action(LIN_SYS_TGKILL) == LIN_ACT_KILL);
    CHECK(lin_abi_action(LIN_SYS_RT_SIGRETURN) == LIN_ACT_SIGRETURN);
    CHECK(lin_abi_action(LIN_SYS_RT_SIGPENDING) == LIN_ACT_SIGPENDING);
    CHECK(lin_abi_action(137) == LIN_ACT_SIGTIMEDWAIT);
    CHECK(lin_abi_action(0) == LIN_ACT_UNKNOWN);
    CHECK(lin_abi_action(0xFFFFFFFFFFFFFFFFULL) == LIN_ACT_UNKNOWN);

    /* No claimed number may sit in the native range: 0..9 are V2's, and a
     * personality that shadowed one would change the native ABI. */
    {
        static const uint64_t claimed[] = {17,  56,  57,  63,  64,  66,  93,  94,  96,  99,  113, 114,
                                          124, 129, 130, 131, 134, 135, 136, 137, 139, 160, 172, 174, 175,
                                          176, 177, 178, 214, 215, 222, 226, 261, 278};
        for (unsigned i = 0; i < sizeof(claimed) / sizeof(claimed[0]); i++)
            CHECK(!lin_abi_shadows_native(claimed[i]));
        /* Sanity on the helper itself: the whole native range is 0..9. */
        for (uint64_t n = 0; n <= 9; n++)
            CHECK(lin_abi_shadows_native(n));
    }

    /* Linux reports failure as a negative a0. */
    CHECK(lin_abi_err(LIN_EBADF) == -9);
    CHECK(lin_abi_err(LIN_ENOSYS) == -38);

    /* Only the two console fds write; a file fd has no filesystem here, so it
     * must be -EBADF rather than a silent drop. */
    CHECK(lin_abi_write_fd_ok(1));
    CHECK(lin_abi_write_fd_ok(2));
    CHECK(!lin_abi_write_fd_ok(0));
    CHECK(!lin_abi_write_fd_ok(3));
    CHECK(!lin_abi_write_fd_ok(0xFFFFFFFFFFFFFFFFULL));

    /* The write count is capped, and a bounded partial write is what Linux
     * lets an implementation do. */
    CHECK(lin_abi_write_len(0) == 0);
    CHECK(lin_abi_write_len(5) == 5);
    CHECK(lin_abi_write_len(LINUX_WRITE_MAX) == LINUX_WRITE_MAX);
    CHECK(lin_abi_write_len(LINUX_WRITE_MAX + 1) == LINUX_WRITE_MAX);
    CHECK(lin_abi_write_len(0xFFFFFFFFFFFFFFFFULL) == LINUX_WRITE_MAX);

    /* utsname: Linux copies all six fields, so a short buffer is refused
     * rather than partially filled. The header must fit the field it names. */
    CHECK(lin_abi_utsname_len_ok(LIN_UTS_BYTES));
    CHECK(lin_abi_utsname_len_ok(LIN_UTS_BYTES + 1));
    CHECK(!lin_abi_utsname_len_ok(LIN_UTS_BYTES - 1));
    CHECK(!lin_abi_utsname_len_ok(0));
    CHECK(strcmp(LIN_UTS_MACHINE, "riscv64") == 0); /* the field that must never lie */
    CHECK(strcmp(LIN_UTS_SYSNAME, "Linux") == 0);  /* the string programs branch on */

    /* sigaction: only the two states that need no delivery may succeed. A real
     * handler means the program is about to rely on being called, so it gets
     * -ENOSYS and learns it cannot have signals instead of losing them. */
    CHECK(lin_abi_sigaction_ok(LIN_SIG_DFL));
    CHECK(lin_abi_sigaction_ok(LIN_SIG_IGN));
    CHECK(!lin_abi_sigaction_ok(0x1000));            /* a handler address */
    CHECK(!lin_abi_sigaction_ok(0xFFFFFFFFFFFFFFFFULL));

    /* brk: query reports; shrink is allowed; a grow beyond what the loader
     * mapped is refused by returning the OLD break (Linux's convention). */
    CHECK(lin_abi_brk(0x1000, 0, 0x1000) == 0x1000);          /* query */
    CHECK(lin_abi_brk(0x3000, 0x2000, 0x3000) == 0x2000);     /* shrink */
    CHECK(lin_abi_brk(0x3000, 0x3000, 0x3000) == 0x3000);     /* no change */
    CHECK(lin_abi_brk(0x3000, 0x4000, 0x3000) == 0x3000);     /* refused grow */
    CHECK(lin_abi_brk(0x3000, 0x4000, 0x5000) == 0x4000);     /* grow inside */
    CHECK(lin_abi_brk(0, 0, 0) == 0);                         /* no image */

    printf("PASS: test_linux_abi\n");
    return 0;
}
