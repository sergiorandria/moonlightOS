/*
 * time_getdate.h - getdate template lookup over strptime.
 *
 * Verbatim split from time.c; included only by time.c in the libc
 * single-TU build. Not standalone: shares civil-date helpers and
 * syscall wrappers defined in earlier unity headers.
 */
#ifndef LIBC_TIME_GETDATE_H
#define LIBC_TIME_GETDATE_H

/* ---- getdate: DATEMSK template list over strptime ---- */

#include <stdlib.h>

struct tm *getdate(const char *s) {
    static struct tm tm;
    const char *mask;
    FILE *fp;
    char line[256];
    if (!s) {
        errno = EINVAL;
        return 0;
    }
    mask = getenv("DATEMSK");
    if (!mask || !*mask) {
        errno = EINVAL; /* getdate_err = 1 */
        return 0;
    }
    fp = fopen(mask, "r");
    if (!fp) return 0;
    while (fgets(line, sizeof(line), fp)) {
        char *nl;
        struct tm cand;
        memset(&cand, 0, sizeof(cand));
        nl = strchr(line, '\n');
        if (nl) *nl = '\0';
        if (!line[0] || line[0] == '#') continue;
        if (strptime(s, line, &cand)) {
            fclose(fp);
            tm = cand;
            return &tm;
        }
    }
    fclose(fp);
    errno = EINVAL; /* getdate_err = 7/8 (no match) */
    return 0;
}

int getdate_err = 0;

#endif /* LIBC_TIME_GETDATE_H */
