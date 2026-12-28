/*
 * lin_abi_limit.h - clock support, rlimit table and timespec helpers.
 *
 * Verbatim split from linux_abi.h; included only by linux_abi.h in
 * each including single-TU build. Not standalone: depends on the
 * Linux ABI constants and types defined by earlier unity headers.
 */
#ifndef V2_LIN_ABI_LIMIT_H
#define V2_LIN_ABI_LIMIT_H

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

#endif /* V2_LIN_ABI_LIMIT_H */
