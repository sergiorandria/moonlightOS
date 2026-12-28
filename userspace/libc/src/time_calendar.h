/*
 * time_calendar.h - calendar conversions, formatting and clock_nanosleep.
 *
 * Verbatim split from time.c; included only by time.c in the libc
 * single-TU build. Not standalone: shares civil-date helpers and
 * syscall wrappers defined in earlier unity headers.
 */
#ifndef LIBC_TIME_CALENDAR_H
#define LIBC_TIME_CALENDAR_H

/* ---- calendar extras (all UTC: localtime == gmtime, documented) ---- */

static int ml_is_leap(long y) {
    return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
}

static struct tm *ml_break_r(time_t t, struct tm *tm) {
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
    weekday = (days % 7 + 7 + 4) % 7;
    tm->tm_sec = (int)(rem % 60);
    tm->tm_min = (int)((rem / 60) % 60);
    tm->tm_hour = (int)(rem / 3600);
    tm->tm_mday = d;
    tm->tm_mon = m - 1;
    tm->tm_year = (int)(y - 1900);
    tm->tm_wday = (int)weekday;
    {
        int yday = 0, leap = ml_is_leap(y);
        for (i = 0; i < m - 1; i++) yday += mdays[i];
        if (leap && m > 2) yday++;
        tm->tm_yday = yday + d - 1;
    }
    tm->tm_isdst = 0;
    return tm;
}

struct tm *gmtime_r(const time_t *t, struct tm *tm) {
    if (!t || !tm) return 0;
    return ml_break_r(*t, tm);
}

struct tm *localtime_r(const time_t *t, struct tm *tm) {
    return gmtime_r(t, tm); /* UTC: no zone database (documented) */
}

time_t timegm(struct tm *tm) {
    long y;
    int m;
    long days;
    long long secs;
    if (!tm) return (time_t)-1;
    y = (long)tm->tm_year + 1900;
    m = tm->tm_mon + 1;
    /* Normalization is inherent: days-from-civil + clock fields fold
     * out-of-range inputs (mktime contract). tm_yday/tm_wday ignored. */
    days = ml_days(y, m, tm->tm_mday);
    secs = (long long)days * 86400ll + (long long)tm->tm_hour * 3600ll +
           (long long)tm->tm_min * 60ll + (long long)tm->tm_sec;
    return (time_t)secs;
}

time_t mktime(struct tm *tm) {
    time_t t;
    if (!tm) return (time_t)-1;
    t = timegm(tm);
    /* Normalize the caller's fields (mktime contract): re-break. */
    ml_break_r(t, tm);
    return t;
}

double difftime(time_t a, time_t b) { return (double)a - (double)b; }

char *asctime_r(const struct tm *tm, char *buf) {
    static const char wday[7][4] = {"Sun", "Mon", "Tue", "Wed",
                                    "Thu", "Fri", "Sat"};
    static const char mon[12][4] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int wd, mo, i = 0;
    char *p;
    if (!tm || !buf) return 0;
    wd = (tm->tm_wday < 0 || tm->tm_wday > 6) ? 0 : tm->tm_wday;
    mo = (tm->tm_mon < 0 || tm->tm_mon > 11) ? 0 : tm->tm_mon;
    p = buf;
    for (i = 0; i < 3; i++) *p++ = wday[wd][i];
    *p++ = ' ';
    for (i = 0; i < 3; i++) *p++ = mon[mo][i];
    *p++ = ' ';
    *p++ = (char)('0' + tm->tm_mday / 10);
    *p++ = (char)('0' + tm->tm_mday % 10);
    *p++ = ' ';
    *p++ = (char)('0' + tm->tm_hour / 10);
    *p++ = (char)('0' + tm->tm_hour % 10);
    *p++ = ':';
    *p++ = (char)('0' + tm->tm_min / 10);
    *p++ = (char)('0' + tm->tm_min % 10);
    *p++ = ':';
    *p++ = (char)('0' + tm->tm_sec / 10);
    *p++ = (char)('0' + tm->tm_sec % 10);
    *p++ = ' ';
    {
        /* Year, at least 4 digits (wider for far futures/past). */
        long y = (long)tm->tm_year + 1900;
        char yb[24];
        int yl = 0, k;
        unsigned long ay;
        if (y < 0) {
            *p++ = '-';
            ay = (unsigned long)(-y);
        } else {
            ay = (unsigned long)y;
        }
        do {
            yb[yl++] = (char)('0' + ay % 10);
            ay /= 10;
        } while (ay > 0);
        while (yl < 4) yb[yl++] = '0';
        for (k = yl - 1; k >= 0; k--) *p++ = yb[k];
    }
    *p++ = '\n';
    *p = '\0';
    return buf;
}

char *asctime(const struct tm *tm) {
    static char ml_asc_buf[64];
    return asctime_r(tm, ml_asc_buf);
}

char *ctime_r(const time_t *t, char *buf) {
    struct tm tm;
    if (!t || !buf) return 0;
    return asctime_r(localtime_r(t, &tm), buf);
}

char *ctime(const time_t *t) {
    static char ml_ct_buf[64];
    return ctime_r(t, ml_ct_buf);
}

int timespec_get(struct timespec *ts, int base) {
    if (!ts || base != TIME_UTC) return 0;
    if (clock_gettime(CLOCK_REALTIME, ts) != 0) return 0;
    return TIME_UTC;
}

int clock_nanosleep(clockid_t id, int flags, const struct timespec *req,
                    struct timespec *rem) {
    long r;
    if (!req || req->tv_nsec < 0 || req->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return EINVAL;
    }
    if (id != CLOCK_REALTIME && id != CLOCK_MONOTONIC &&
        id != CLOCK_PROCESS_CPUTIME_ID) {
        errno = EINVAL;
        return EINVAL;
    }
    r = __ml_call6(LX_SYS_clock_nanosleep, (long)id, (long)flags,
                   (long)req, (long)rem, 0, 0);
    if (r < 0 && r >= -4095) {
        errno = (int)-r;
        return (int)-r;
    }
    return 0;
}


#endif /* LIBC_TIME_CALENDAR_H */
