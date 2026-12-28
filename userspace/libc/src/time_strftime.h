/*
 * time_strftime.h - UTC strftime formatting engine.
 *
 * Verbatim split from time.c; included only by time.c in the libc
 * single-TU build. Not standalone: shares civil-date helpers and
 * syscall wrappers defined in earlier unity headers.
 */
#ifndef LIBC_TIME_STRFTIME_H
#define LIBC_TIME_STRFTIME_H

/* ---- strftime (UTC; %Z -> "UTC", %z -> "+0000") ---- */

static size_t ml_sf_emit(char *s, size_t n, size_t pos, const char *t,
                         size_t tl) {
    size_t i;
    for (i = 0; i < tl; i++) {
        if (pos < n) s[pos] = t[i];
        pos++;
    }
    return pos;
}

static size_t ml_sf_num(char *s, size_t n, size_t pos, long v, int width) {
    char b[24];
    int i = 0, neg = 0;
    unsigned long u;
    if (v < 0) {
        neg = 1;
        u = (unsigned long)(-v);
    } else {
        u = (unsigned long)v;
    }
    do {
        b[i++] = (char)('0' + u % 10);
        u /= 10;
    } while (u > 0);
    while (i < width) b[i++] = '0';
    if (neg) b[i++] = '-';
    while (i > 0) {
        i--;
        if (pos < n) s[pos] = b[i];
        pos++;
    }
    return pos;
}

/* ISO-8601 week/year for %V/%G/%g (pure civil math). */
static void ml_iso_week(const struct tm *tm, long *iso_y, int *iso_w) {
    /* Monday-based weekday (Mon=0), ordinal day, then week calc. */
    long y = (long)tm->tm_year + 1900;
    int dow = (tm->tm_wday + 6) % 7;
    int doy = tm->tm_yday + 1;
    int w = (doy - dow + 9) / 7; /* candidate week */
    int dec31dow;
    int weeks;
    /* Weekday of Dec 31 this year. */
    {
        long jan1 = ml_days(y, 1, 1);
        int jan1dow = (int)((jan1 % 7 + 7 + 4) % 7); /* Sun=0 */
        int jan1m = (jan1dow + 6) % 7;               /* Mon=0 */
        int ylen = ml_is_leap(y) ? 366 : 365;
        dec31dow = (jan1m + ylen - 1) % 7;
        /* Years starting Thursday (or Wed in leap) have 53 weeks. */
        weeks = (jan1m == 3 || (ml_is_leap(y) && jan1m == 2)) ? 53 : 52;
        (void)dec31dow;
    }
    if (w < 1) {
        long py = y - 1;
        long pjan1 = ml_days(py, 1, 1);
        int pjan1m = (int)(((pjan1 % 7 + 7 + 4) % 7 + 6) % 7);
        *iso_y = py;
        *iso_w = (pjan1m == 3 || (ml_is_leap(py) && pjan1m == 2)) ? 53 : 52;
        return;
    }
    if (w > weeks) {
        *iso_y = y + 1;
        *iso_w = 1;
        return;
    }
    *iso_y = y;
    *iso_w = w;
}

size_t strftime(char *s, size_t n, const char *fmt, const struct tm *tm) {
    static const char *wd_full[7] = {"Sunday",   "Monday", "Tuesday",
                                     "Wednesday", "Thursday", "Friday",
                                     "Saturday"};
    static const char *wd_ab[7] = {"Sun", "Mon", "Tue", "Wed",
                                   "Thu", "Fri", "Sat"};
    static const char *mo_full[12] = {
        "January", "February", "March",     "April",   "May",      "June",
        "July",    "August",   "September", "October", "November", "December"};
    static const char *mo_ab[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    size_t pos = 0;
    int wd, mo;
    if (!s || !fmt || !tm) return 0;
    wd = (tm->tm_wday < 0 || tm->tm_wday > 6) ? 0 : tm->tm_wday;
    mo = (tm->tm_mon < 0 || tm->tm_mon > 11) ? 0 : tm->tm_mon;
    while (*fmt) {
        char tmp[32];
        if (*fmt != '%') {
            if (pos < n) s[pos] = *fmt;
            pos++;
            fmt++;
            continue;
        }
        fmt++;
        switch (*fmt) {
        case 'a':
            pos = ml_sf_emit(s, n, pos, wd_ab[wd], 3);
            break;
        case 'A':
            pos = ml_sf_emit(s, n, pos, wd_full[wd], strlen(wd_full[wd]));
            break;
        case 'b':
        case 'h':
            pos = ml_sf_emit(s, n, pos, mo_ab[mo], 3);
            break;
        case 'B':
            pos = ml_sf_emit(s, n, pos, mo_full[mo], strlen(mo_full[mo]));
            break;
        case 'c':
            pos = ml_sf_emit(s, n, pos, wd_ab[wd], 3);
            pos = ml_sf_emit(s, n, pos, " ", 1);
            pos = ml_sf_emit(s, n, pos, mo_ab[mo], 3);
            pos = ml_sf_emit(s, n, pos, " ", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_mday, 2);
            pos = ml_sf_emit(s, n, pos, " ", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_hour, 2);
            pos = ml_sf_emit(s, n, pos, ":", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_min, 2);
            pos = ml_sf_emit(s, n, pos, ":", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_sec, 2);
            pos = ml_sf_emit(s, n, pos, " ", 1);
            pos = ml_sf_num(s, n, pos, (long)tm->tm_year + 1900, 4);
            break;
        case 'C':
            pos = ml_sf_num(s, n, pos,
                            ((long)tm->tm_year + 1900) / 100, 2);
            break;
        case 'd':
            pos = ml_sf_num(s, n, pos, tm->tm_mday, 2);
            break;
        case 'D':
            pos = ml_sf_num(s, n, pos, tm->tm_mon + 1, 2);
            pos = ml_sf_emit(s, n, pos, "/", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_mday, 2);
            pos = ml_sf_emit(s, n, pos, "/", 1);
            pos = ml_sf_num(s, n, pos,
                            ((long)tm->tm_year + 1900) % 100, 2);
            break;
        case 'e':
            tmp[0] = (char)('0' + tm->tm_mday / 10);
            tmp[1] = (char)('0' + tm->tm_mday % 10);
            if (tmp[0] == '0') tmp[0] = ' ';
            pos = ml_sf_emit(s, n, pos, tmp, 2);
            break;
        case 'F':
            pos = ml_sf_num(s, n, pos, (long)tm->tm_year + 1900, 4);
            pos = ml_sf_emit(s, n, pos, "-", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_mon + 1, 2);
            pos = ml_sf_emit(s, n, pos, "-", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_mday, 2);
            break;
        case 'G': {
            long iy;
            int iw;
            ml_iso_week(tm, &iy, &iw);
            pos = ml_sf_num(s, n, pos, iy, 4);
            break;
        }
        case 'g': {
            long iy;
            int iw;
            ml_iso_week(tm, &iy, &iw);
            pos = ml_sf_num(s, n, pos, iy % 100, 2);
            break;
        }
        case 'H':
            pos = ml_sf_num(s, n, pos, tm->tm_hour, 2);
            break;
        case 'I': {
            int h = tm->tm_hour % 12;
            pos = ml_sf_num(s, n, pos, h == 0 ? 12 : h, 2);
            break;
        }
        case 'j':
            pos = ml_sf_num(s, n, pos, tm->tm_yday + 1, 3);
            break;
        case 'k':
            tmp[0] = (char)('0' + tm->tm_hour / 10);
            tmp[1] = (char)('0' + tm->tm_hour % 10);
            if (tmp[0] == '0') tmp[0] = ' ';
            pos = ml_sf_emit(s, n, pos, tmp, 2);
            break;
        case 'l': {
            int h = tm->tm_hour % 12;
            if (h == 0) h = 12;
            tmp[0] = (char)('0' + h / 10);
            tmp[1] = (char)('0' + h % 10);
            if (tmp[0] == '0') tmp[0] = ' ';
            pos = ml_sf_emit(s, n, pos, tmp, 2);
            break;
        }
        case 'm':
            pos = ml_sf_num(s, n, pos, tm->tm_mon + 1, 2);
            break;
        case 'M':
            pos = ml_sf_num(s, n, pos, tm->tm_min, 2);
            break;
        case 'n':
            pos = ml_sf_emit(s, n, pos, "\n", 1);
            break;
        case 'p':
            pos = ml_sf_emit(s, n, pos, tm->tm_hour < 12 ? "AM" : "PM",
                             2);
            break;
        case 'r': {
            int h = tm->tm_hour % 12;
            if (h == 0) h = 12;
            pos = ml_sf_num(s, n, pos, h, 2);
            pos = ml_sf_emit(s, n, pos, ":", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_min, 2);
            pos = ml_sf_emit(s, n, pos, ":", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_sec, 2);
            pos = ml_sf_emit(s, n, pos, tm->tm_hour < 12 ? " AM" : " PM",
                             3);
            break;
        }
        case 'R':
            pos = ml_sf_num(s, n, pos, tm->tm_hour, 2);
            pos = ml_sf_emit(s, n, pos, ":", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_min, 2);
            break;
        case 'S':
            pos = ml_sf_num(s, n, pos, tm->tm_sec, 2);
            break;
        case 's': {
            /* Seconds since the epoch (UTC, like timegm). */
            struct tm cp = *tm;
            time_t t = timegm(&cp);
            char b[24];
            int i = 0, k;
            unsigned long long u =
                t < 0 ? (unsigned long long)(-(long long)t)
                      : (unsigned long long)t;
            if (t < 0) pos = ml_sf_emit(s, n, pos, "-", 1);
            do {
                b[i++] = (char)('0' + u % 10);
                u /= 10;
            } while (u > 0);
            for (k = i - 1; k >= 0; k--) {
                if (pos < n) s[pos] = b[k];
                pos++;
            }
            break;
        }
        case 'T':
            pos = ml_sf_num(s, n, pos, tm->tm_hour, 2);
            pos = ml_sf_emit(s, n, pos, ":", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_min, 2);
            pos = ml_sf_emit(s, n, pos, ":", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_sec, 2);
            break;
        case 't':
            pos = ml_sf_emit(s, n, pos, "\t", 1);
            break;
        case 'u':
            pos = ml_sf_num(s, n, pos, wd == 0 ? 7 : wd, 0);
            break;
        case 'U': {
            /* Week number, Sunday-first (days before first Sunday are
             * week 0). */
            int jan1w = (wd - tm->tm_yday % 7 + 700) % 7;
            int w = (tm->tm_yday + 7 - ((7 - jan1w) % 7)) / 7;
            pos = ml_sf_num(s, n, pos, w, 2);
            break;
        }
        case 'V': {
            long iy;
            int iw;
            ml_iso_week(tm, &iy, &iw);
            pos = ml_sf_num(s, n, pos, iw, 2);
            break;
        }
        case 'w':
            pos = ml_sf_num(s, n, pos, wd, 0);
            break;
        case 'W': {
            /* Week number, Monday-first. */
            int jan1w = (wd - tm->tm_yday % 7 + 700) % 7;
            int jan1m = (jan1w + 6) % 7;
            int w = (tm->tm_yday + 7 - ((7 - jan1m) % 7)) / 7;
            pos = ml_sf_num(s, n, pos, w, 2);
            break;
        }
        case 'x':
            pos = ml_sf_num(s, n, pos, tm->tm_mon + 1, 2);
            pos = ml_sf_emit(s, n, pos, "/", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_mday, 2);
            pos = ml_sf_emit(s, n, pos, "/", 1);
            pos = ml_sf_num(s, n, pos,
                            ((long)tm->tm_year + 1900) % 100, 2);
            break;
        case 'X':
            pos = ml_sf_num(s, n, pos, tm->tm_hour, 2);
            pos = ml_sf_emit(s, n, pos, ":", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_min, 2);
            pos = ml_sf_emit(s, n, pos, ":", 1);
            pos = ml_sf_num(s, n, pos, tm->tm_sec, 2);
            break;
        case 'y':
            pos = ml_sf_num(s, n, pos,
                            ((long)tm->tm_year + 1900) % 100, 2);
            break;
        case 'Y':
            pos = ml_sf_num(s, n, pos, (long)tm->tm_year + 1900, 4);
            break;
        case 'z':
            pos = ml_sf_emit(s, n, pos, "+0000", 5);
            break;
        case 'Z':
            pos = ml_sf_emit(s, n, pos, "UTC", 3);
            break;
        case '%':
            pos = ml_sf_emit(s, n, pos, "%", 1);
            break;
        default:
            /* Unknown: echo literally (same rule as printf). */
            pos = ml_sf_emit(s, n, pos, "%", 1);
            if (*fmt) {
                if (pos < n) s[pos] = *fmt;
                pos++;
            }
            break;
        }
        if (*fmt) fmt++;
        (void)tmp;
    }
    if (n == 0) return 0;
    if (pos >= n) {
        s[n - 1] = '\0';
        return 0; /* truncated: C returns 0 when nothing fits */
    }
    s[pos] = '\0';
    return pos;
}


#endif /* LIBC_TIME_STRFTIME_H */
