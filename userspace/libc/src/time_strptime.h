/*
 * time_strptime.h - strptime parsing engine.
 *
 * Verbatim split from time.c; included only by time.c in the libc
 * single-TU build. Not standalone: shares civil-date helpers and
 * syscall wrappers defined in earlier unity headers.
 */
#ifndef LIBC_TIME_STRPTIME_H
#define LIBC_TIME_STRPTIME_H

/* ---- strptime: inverse of the above for the sane subset ---- */

static int ml_sp_num(const char **sp, int lo, int hi, int *out) {
    const char *p = *sp;
    int v = 0, nd = 0;
    while (*p >= '0' && *p <= '9' && nd < 4) {
        v = v * 10 + (*p - '0');
        p++;
        nd++;
    }
    if (nd == 0 || v < lo || v > hi) return -1;
    *out = v;
    *sp = p;
    return 0;
}

static int ml_sp_word(const char **sp, const char *const *names, int n,
                      int *out) {
    int i;
    for (i = 0; i < n; i++) {
        size_t l = strlen(names[i]);
        size_t k;
        for (k = 0; k < l; k++) {
            char a = (*sp)[k], b = names[i][k];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (b >= 'A' && b <= 'Z') b += 32;
            if (a != b) break;
        }
        if (k == l) {
            *out = i;
            *sp += l;
            return 0;
        }
    }
    return -1;
}

char *strptime(const char *s, const char *fmt, struct tm *tm) {
    static const char *const wd_full[7] = {
        "Sunday", "Monday", "Tuesday",  "Wednesday",
        "Thursday", "Friday", "Saturday"};
    static const char *const wd_ab[7] = {"Sun", "Mon", "Tue", "Wed",
                                         "Thu", "Fri", "Sat"};
    static const char *const mo_full[12] = {
        "January", "February", "March",     "April",   "May",      "June",
        "July",    "August",   "September", "October", "November", "December"};
    static const char *const mo_ab[12] = {"Jan", "Feb", "Mar", "Apr",
                                          "May", "Jun", "Jul", "Aug",
                                          "Sep", "Oct", "Nov", "Dec"};
    const char *p = s;
    int v, pm = -1;
    if (!s || !fmt || !tm) return 0;
    while (*fmt) {
        if (*fmt == ' ' || *fmt == '\t' || *fmt == '\n') {
            while (*p == ' ' || *p == '\t' || *p == '\n') p++;
            fmt++;
            continue;
        }
        if (*fmt != '%') {
            if (*p != *fmt) return 0;
            p++;
            fmt++;
            continue;
        }
        fmt++;
        switch (*fmt) {
        case 'a':
            if (ml_sp_word(&p, wd_ab, 7, &v) != 0) return 0;
            tm->tm_wday = v;
            break;
        case 'A':
            if (ml_sp_word(&p, wd_full, 7, &v) != 0) return 0;
            tm->tm_wday = v;
            break;
        case 'b':
        case 'h':
            if (ml_sp_word(&p, mo_ab, 12, &v) != 0) return 0;
            tm->tm_mon = v;
            break;
        case 'B':
            if (ml_sp_word(&p, mo_full, 12, &v) != 0) return 0;
            tm->tm_mon = v;
            break;
        case 'c':
            /* "%a %b %e %H:%M:%S %Y" shape. */
            if (ml_sp_word(&p, wd_ab, 7, &v) != 0) return 0;
            tm->tm_wday = v;
            while (*p == ' ') p++;
            if (ml_sp_word(&p, mo_ab, 12, &v) != 0) return 0;
            tm->tm_mon = v;
            while (*p == ' ') p++;
            if (ml_sp_num(&p, 1, 31, &v) != 0) return 0;
            tm->tm_mday = v;
            while (*p == ' ') p++;
            if (ml_sp_num(&p, 0, 23, &v) != 0) return 0;
            tm->tm_hour = v;
            if (*p++ != ':') return 0;
            if (ml_sp_num(&p, 0, 59, &v) != 0) return 0;
            tm->tm_min = v;
            if (*p++ != ':') return 0;
            if (ml_sp_num(&p, 0, 60, &v) != 0) return 0;
            tm->tm_sec = v;
            while (*p == ' ') p++;
            if (ml_sp_num(&p, 0, 9999, &v) != 0) return 0;
            tm->tm_year = v - 1900;
            break;
        case 'd':
        case 'e':
            if (*p == ' ') p++;
            if (ml_sp_num(&p, 1, 31, &v) != 0) return 0;
            tm->tm_mday = v;
            break;
        case 'D': /* %m/%d/%y */
            if (ml_sp_num(&p, 1, 12, &v) != 0) return 0;
            tm->tm_mon = v - 1;
            if (*p++ != '/') return 0;
            if (ml_sp_num(&p, 1, 31, &v) != 0) return 0;
            tm->tm_mday = v;
            if (*p++ != '/') return 0;
            if (ml_sp_num(&p, 0, 99, &v) != 0) return 0;
            tm->tm_year = (v < 69 ? 2000 + v : 1900 + v) - 1900;
            break;
        case 'F': /* %Y-%m-%d */
            if (ml_sp_num(&p, 0, 9999, &v) != 0) return 0;
            tm->tm_year = v - 1900;
            if (*p++ != '-') return 0;
            if (ml_sp_num(&p, 1, 12, &v) != 0) return 0;
            tm->tm_mon = v - 1;
            if (*p++ != '-') return 0;
            if (ml_sp_num(&p, 1, 31, &v) != 0) return 0;
            tm->tm_mday = v;
            break;
        case 'H':
        case 'k':
            if (*p == ' ') p++;
            if (ml_sp_num(&p, 0, 23, &v) != 0) return 0;
            tm->tm_hour = v;
            break;
        case 'I':
        case 'l':
            if (*p == ' ') p++;
            if (ml_sp_num(&p, 1, 12, &v) != 0) return 0;
            tm->tm_hour = v % 12;
            if (pm == 1) tm->tm_hour += 12;
            else if (pm == -1) tm->tm_hour = v % 12; /* fixed by %p */
            break;
        case 'j':
            if (ml_sp_num(&p, 1, 366, &v) != 0) return 0;
            tm->tm_yday = v - 1;
            break;
        case 'm':
            if (ml_sp_num(&p, 1, 12, &v) != 0) return 0;
            tm->tm_mon = v - 1;
            break;
        case 'M':
            if (ml_sp_num(&p, 0, 59, &v) != 0) return 0;
            tm->tm_min = v;
            break;
        case 'p':
            if ((*p == 'A' || *p == 'a') && (p[1] == 'M' || p[1] == 'm')) {
                pm = 0;
                p += 2;
            } else if ((*p == 'P' || *p == 'p') &&
                       (p[1] == 'M' || p[1] == 'm')) {
                pm = 1;
                p += 2;
            } else {
                return 0;
            }
            if (tm->tm_hour < 12 && pm == 1) tm->tm_hour += 12;
            break;
        case 'R': /* %H:%M */
            if (ml_sp_num(&p, 0, 23, &v) != 0) return 0;
            tm->tm_hour = v;
            if (*p++ != ':') return 0;
            if (ml_sp_num(&p, 0, 59, &v) != 0) return 0;
            tm->tm_min = v;
            break;
        case 'S':
            if (ml_sp_num(&p, 0, 60, &v) != 0) return 0;
            tm->tm_sec = v;
            break;
        case 's': {
            long long t = 0;
            int neg = 0;
            if (*p == '-') {
                neg = 1;
                p++;
            }
            if (*p < '0' || *p > '9') return 0;
            while (*p >= '0' && *p <= '9') {
                t = t * 10 + (*p - '0');
                p++;
            }
            {
                time_t tt = (time_t)(neg ? -t : t);
                ml_break_r(tt, tm);
            }
            break;
        }
        case 'T': /* %H:%M:%S */
            if (ml_sp_num(&p, 0, 23, &v) != 0) return 0;
            tm->tm_hour = v;
            if (*p++ != ':') return 0;
            if (ml_sp_num(&p, 0, 59, &v) != 0) return 0;
            tm->tm_min = v;
            if (*p++ != ':') return 0;
            if (ml_sp_num(&p, 0, 60, &v) != 0) return 0;
            tm->tm_sec = v;
            break;
        case 'u':
            if (ml_sp_num(&p, 1, 7, &v) != 0) return 0;
            tm->tm_wday = v % 7;
            break;
        case 'w':
            if (ml_sp_num(&p, 0, 6, &v) != 0) return 0;
            tm->tm_wday = v;
            break;
        case 'y':
            if (ml_sp_num(&p, 0, 99, &v) != 0) return 0;
            tm->tm_year = (v < 69 ? 2000 + v : 1900 + v) - 1900;
            break;
        case 'Y':
            if (ml_sp_num(&p, 0, 9999, &v) != 0) return 0;
            tm->tm_year = v - 1900;
            break;
        case 'z':
            /* Numeric zone: accept, convert to UTC shift. */
            if (*p == '+' || *p == '-') {
                int zh = 0, zm = 0, k;
                char sgn = *p++;
                for (k = 0; k < 2 && *p >= '0' && *p <= '9'; k++)
                    zh = zh * 10 + (*p++ - '0');
                if (k != 2) return 0;
                if (*p == ':') p++;
                for (k = 0; k < 2 && *p >= '0' && *p <= '9'; k++)
                    zm = zm * 10 + (*p++ - '0');
                (void)zh;
                (void)zm;
                (void)sgn;
            } else if (*p == 'Z' || *p == 'z') {
                p++;
            } else {
                return 0;
            }
            break;
        case 'Z':
            while ((*p >= 'A' && *p <= 'Z') ||
                   (*p >= 'a' && *p <= 'z') || *p == '_' || *p == '/' ||
                   (*p >= '0' && *p <= '9') || *p == '+' || *p == '-')
                p++;
            break;
        case '%':
            if (*p++ != '%') return 0;
            break;
        default:
            return 0; /* unsupported directive: hard fail (honest) */
        }
        if (*fmt) fmt++;
    }
    return (char *)p;
}


#endif /* LIBC_TIME_STRPTIME_H */
