/*
 * time_clock.h - clock syscalls, civil breakdown and nanosleep.
 *
 * Verbatim split from time.c; included only by time.c in the libc
 * single-TU build. Not standalone: shares civil-date helpers and
 * syscall wrappers defined in earlier unity headers.
 */
#ifndef LIBC_TIME_CLOCK_H
#define LIBC_TIME_CLOCK_H

int clock_gettime(clockid_t id, struct timespec *ts) {
    return (int)__ml_ret(__ML_SYS2(LX_SYS_clock_gettime, id, ts));
}

int clock_getres(clockid_t id, struct timespec *ts) {
    return (int)__ml_ret(__ML_SYS2(LX_SYS_clock_getres, id, ts));
}

int gettimeofday(struct timeval *tv, void *tz) {
    return (int)__ml_ret(__ML_SYS2(LX_SYS_gettimeofday, tv, tz));
}

time_t time(time_t *t) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) return (time_t)-1;
    if (t) *t = ts.tv_sec;
    return ts.tv_sec;
}

/* Days-from-civil (Howard Hinnant): epoch days for y/m/d. */
static long ml_days(long y, int m, int d) {
    y -= m <= 2;
    {
        long era = (y >= 0 ? y : y - 399) / 400;
        unsigned yoe = (unsigned)(y - era * 400);
        unsigned doy =
            (153u * (unsigned)(m + (m > 2 ? -3 : 9)) + 2u) / 5u +
            (unsigned)(d - 1);
        unsigned doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
        return era * 146097 + (long)doe - 719468;
    }
}

static struct tm ml_tm_buf;

static struct tm *ml_break(time_t t) {
    long days = t / 86400;
    long rem = t % 86400;
    long y, weekday;
    int m, d, i;
    static const int mdays[12] = {31, 28, 31, 30, 31, 30,
                                  31, 31, 30, 31, 30, 31};
    if (rem < 0) {
        rem += 86400;
        days--;
    }
    /* civil-from-days */
    {
        long z = days + 719468;
        long era = (z >= 0 ? z : z - 146096) / 146097;
        unsigned doe = (unsigned)(z - era * 146097);
        unsigned yoe =
            (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u;
        y = (long)yoe + era * 400;
        {
            unsigned doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
            unsigned mp = (5u * doy + 2u) / 153u;
            d = (int)(doy - (153u * mp + 2u) / 5u + 1u);
            m = (int)(mp + (mp < 10 ? 3 : -9));
            y += (m <= 2);
        }
    }
    weekday = (days % 7 + 7 + 4) % 7; /* 1970-01-01 was Thursday */
    ml_tm_buf.tm_sec = (int)(rem % 60);
    ml_tm_buf.tm_min = (int)((rem / 60) % 60);
    ml_tm_buf.tm_hour = (int)(rem / 3600);
    ml_tm_buf.tm_mday = d;
    ml_tm_buf.tm_mon = m - 1;
    ml_tm_buf.tm_year = (int)(y - 1900);
    ml_tm_buf.tm_wday = (int)weekday;
    {
        int yday = 0, leap = ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0);
        for (i = 0; i < m - 1; i++) yday += mdays[i];
        if (leap && m > 2) yday++;
        ml_tm_buf.tm_yday = yday + d - 1;
    }
    ml_tm_buf.tm_isdst = 0;
    (void)ml_days;
    return &ml_tm_buf;
}

struct tm *gmtime(const time_t *t) {
    if (!t) return 0;
    return ml_break(*t);
}

struct tm *localtime(const time_t *t) {
    /* No timezone database: UTC (documented). */
    return gmtime(t);
}

int nanosleep(const struct timespec *req, struct timespec *rem) {
    long r;
    if (!req || req->tv_sec < 0 || req->tv_nsec < 0 ||
        req->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return -1;
    }
    /* Real tick sleep in the kernel (single ecall, yield-safe). */
    r = __ml_call6(LX_SYS_nanosleep, (long)req, (long)rem, 0, 0, 0, 0);
    return (int)__ml_ret(r);
}


#endif /* LIBC_TIME_CLOCK_H */
