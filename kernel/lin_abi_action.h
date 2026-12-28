/*
 * lin_abi_action.h - syscall action table, error encoding and fd policy.
 *
 * Verbatim split from linux_abi.h; included only by linux_abi.h in
 * each including single-TU build. Not standalone: depends on the
 * Linux ABI constants and types defined by earlier unity headers.
 */
#ifndef V2_LIN_ABI_ACTION_H
#define V2_LIN_ABI_ACTION_H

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
    LIN_ACT_SIGPENDING,
    LIN_ACT_SIGTIMEDWAIT,
    LIN_ACT_SIGRETURN,
    LIN_ACT_UNAME,
    LIN_ACT_MPROTECT,
    LIN_ACT_CLOCK_GETTIME,
    LIN_ACT_CLOCK_GETRES,
    LIN_ACT_YIELD,
    LIN_ACT_PRLIMIT,
    LIN_ACT_MMAP,
    LIN_ACT_MUNMAP,
    LIN_ACT_KILL,
    LIN_ACT_GETRANDOM,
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
    case LIN_SYS_RT_SIGPENDING:
        return LIN_ACT_SIGPENDING;
    case LIN_SYS_RT_SIGTIMEDWAIT:
        return LIN_ACT_SIGTIMEDWAIT;
    case LIN_SYS_RT_SIGRETURN:
        return LIN_ACT_SIGRETURN;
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
    case LIN_SYS_KILL:
    case LIN_SYS_TKILL:
    case LIN_SYS_TGKILL:
        return LIN_ACT_KILL;
    case LIN_SYS_GETRANDOM:
        return LIN_ACT_GETRANDOM;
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

#endif /* V2_LIN_ABI_ACTION_H */
