/*
 * unistd_misc.h - fd table, effective access and shells database.
 *
 * Verbatim split from unistd.c; included only by unistd.c in the libc
 * single-TU build. Not standalone: shares syscall return helpers and
 * weak managed-fd hooks defined in earlier unity headers.
 */
#ifndef LIBC_UNISTD_MISC_H
#define LIBC_UNISTD_MISC_H

/* ---- fd table utilities ---- */

int getdtablesize(void) {
    long n = sysconf(_SC_OPEN_MAX);
    return n > 0 ? (int)n : 16;
}

int closefrom(int lowfd) {
    int top, fd;
    if (lowfd < 0) {
        errno = EINVAL;
        return -1;
    }
    top = getdtablesize();
    for (fd = lowfd; fd < top; fd++) close(fd);
    return 0;
}

/* ---- effective-id access ---- */

int eaccess(const char *path, int mode) {
    /* Single-user personality: euid == uid, so plain access is exact
     * (no setuid binaries exist to distinguish). */
    return access(path, mode);
}

int euidaccess(const char *path, int mode) { return eaccess(path, mode); }

/* ---- shells database (/etc/shells + built-in fallback) ---- */

static FILE *ml_shells_fp = 0;
static char ml_shells_line[256];
static const char *ml_shells_fallback[] = {"/bin/sh", "/bin/moonsh", 0};
static int ml_shells_fbi = 0;

void setusershell(void) {
    if (ml_shells_fp) fclose(ml_shells_fp);
    ml_shells_fp = fopen("/etc/shells", "r");
    ml_shells_fbi = 0;
}

void endusershell(void) {
    if (ml_shells_fp) fclose(ml_shells_fp);
    ml_shells_fp = 0;
    ml_shells_fbi = 0;
}

char *getusershell(void) {
    if (!ml_shells_fp && ml_shells_fbi == 0) setusershell();
    if (ml_shells_fp) {
        while (fgets(ml_shells_line, sizeof(ml_shells_line),
                      ml_shells_fp)) {
            size_t n;
            if (ml_shells_line[0] == '#' || ml_shells_line[0] == '\n')
                continue;
            n = strlen(ml_shells_line);
            while (n && (ml_shells_line[n - 1] == '\n' ||
                         ml_shells_line[n - 1] == '\r'))
                ml_shells_line[--n] = '\0';
            if (!n) continue;
            return ml_shells_line;
        }
        endusershell();
        ml_shells_fbi = 1; /* fall through to built-ins once */
        if (!ml_shells_fallback[0]) return 0;
    }
    if (ml_shells_fallback[ml_shells_fbi]) return (char *)ml_shells_fallback[ml_shells_fbi++];
    return 0;
}

#endif /* LIBC_UNISTD_MISC_H */
