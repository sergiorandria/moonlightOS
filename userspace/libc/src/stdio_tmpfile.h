/*
 * stdio_tmpfile.h - remove, tmpnam and tmpfile.
 *
 * Verbatim split from stdio.c; included only by stdio.c in the libc
 * single-TU build. Not standalone: shares FILE internals and helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDIO_TMPFILE_H
#define LIBC_STDIO_TMPFILE_H

/* ---- tmpfile/tmpnam/remove ---- */

int remove(const char *path) {
    if (!path) {
        errno = EINVAL;
        return -1;
    }
    return unlink(path);
}

static unsigned ml_tmp_seq = 0;

char *tmpnam(char *s) {
    /* Flat namespace: "mltmp.<pid>.<seq>" (fits NAME_MAX comfortably).
     * NULL asks for an internal rotating buffer (two slots). */
    static char ml_tmp_bufs[2][L_tmpnam];
    static int ml_tmp_which = 0;
    char *b = s ? s : ml_tmp_bufs[ml_tmp_which ^= 1];
    unsigned seq = ml_tmp_seq++ % TMP_MAX;
    snprintf(b, L_tmpnam, "mltmp.%d.%u", getpid(), seq);
    return b;
}

FILE *tmpfile(void) {
    char name[L_tmpnam];
    int fd;
    FILE *f;
    unsigned i;
    /* Unique create (open refuses duplicates without O_EXCL elsewhere,
     * so probe-then-create is safe enough single-hart). */
    for (i = 0; i < TMP_MAX; i++) {
        unsigned seq = ml_tmp_seq++ % TMP_MAX;
        snprintf(name, sizeof(name), "mltmp.%d.%u", getpid(), seq);
        fd = open(name, O_CREAT | O_EXCL | O_RDWR, 0600);
        if (fd >= 0) break;
        if (errno != EEXIST) return 0;
    }
    if (i >= TMP_MAX) {
        errno = EEXIST;
        return 0;
    }
    f = malloc(sizeof(FILE));
    if (!f) {
        close(fd);
        unlink(name);
        return 0;
    }
    memset(f, 0, sizeof(*f));
    f->fd = fd;
    f->tmpname = strdup(name);
    if (!f->tmpname) {
        close(fd);
        unlink(name);
        free(f);
        return 0;
    }
    return f;
}

#endif /* LIBC_STDIO_TMPFILE_H */
