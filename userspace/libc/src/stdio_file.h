/*
 * stdio_file.h - FILE over file descriptors and unformatted I/O.
 *
 * Verbatim split from stdio.c; included only by stdio.c in the libc
 * single-TU build. Not standalone: shares FILE internals and helpers
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDIO_FILE_H
#define LIBC_STDIO_FILE_H

/* ---- FILE over fds ---- */

FILE *fopen(const char *path, const char *mode) {
    int flags = 0, fd;
    FILE *f;
    if (!path || !mode) return 0;
    if (mode[0] == 'r') {
        flags = (mode[1] == '+') ? O_RDWR : O_RDONLY;
    } else if (mode[0] == 'w') {
        flags = O_CREAT | O_TRUNC | ((mode[1] == '+') ? O_RDWR : O_WRONLY);
    } else if (mode[0] == 'a') {
        flags = O_CREAT | O_APPEND | ((mode[1] == '+') ? O_RDWR : O_WRONLY);
    } else {
        return 0;
    }
    fd = open(path, flags, 0666);
    if (fd < 0) return 0;
    f = malloc(sizeof(FILE));
    if (!f) {
        close(fd);
        return 0;
    }
    memset(f, 0, sizeof(FILE));
    f->fd = fd;
    f->eof = 0;
    f->err = 0;
    return f;
}

FILE *fdopen(int fd, const char *mode) {
    FILE *f;
    struct stat st;
    if (!mode || (mode[0] != 'r' && mode[0] != 'w' && mode[0] != 'a'))
        return 0;
    /* Validate the fd through the kernel (fstat fails EBADF). */
    if (fstat(fd, &st) != 0) return 0;
    f = malloc(sizeof(FILE));
    if (!f) return 0;
    memset(f, 0, sizeof(FILE));
    f->fd = fd;
    return f;
}

FILE *freopen(const char *path, const char *mode, FILE *f) {
    int flags = 0, fd;
    if (!f || f == &__ml_stdin || f == &__ml_stdout || f == &__ml_stderr)
        return 0;
    if (!path || !mode) return 0;
    if (mode[0] == 'r') {
        flags = (mode[1] == '+') ? O_RDWR : O_RDONLY;
    } else if (mode[0] == 'w') {
        flags = O_CREAT | O_TRUNC | ((mode[1] == '+') ? O_RDWR : O_WRONLY);
    } else if (mode[0] == 'a') {
        flags = O_CREAT | O_APPEND | ((mode[1] == '+') ? O_RDWR : O_WRONLY);
    } else {
        return 0;
    }
    if (f->kind != 0) {
        /* Memory streams cannot be re-attached: fail cleanly. */
        errno = EINVAL;
        return 0;
    }
    fd = open(path, flags, 0666);
    if (fd < 0) {
        /* C leaves the old stream open on failure: keep f as-is. */
        return 0;
    }
    close(f->fd);
    if (f->tmpname) {
        unlink(f->tmpname);
        free(f->tmpname);
        f->tmpname = 0;
    }
    memset(f, 0, sizeof(FILE));
    f->fd = fd;
    return f;
}

int setvbuf(FILE *f, char *buf, int mode, size_t n) {
    /* Unbuffered implementation: every op is already a direct syscall,
     * so any buffering request is trivially satisfied. Validate the
     * args (real checks, not ignored) and report success. */
    (void)buf;
    (void)n;
    if (!f) {
        errno = EINVAL;
        return -1;
    }
    if (mode != _IOFBF && mode != _IOLBF && mode != _IONBF) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

void setbuf(FILE *f, char *buf) {
    (void)setvbuf(f, buf, buf ? _IOFBF : _IONBF, BUFSIZ);
}

int rename(const char *oldp, const char *newp) {
    /* N7: one atomic renameat2. The old copy-to-destination-then-unlink
     * implementation truncated the destination before the copy completed,
     * so a failure left a partial file and readers could observe it. */
    if (!oldp || !newp) {
        errno = EINVAL;
        return -1;
    }
    return (int)__ml_ret(__ML_SYS6(LX_SYS_renameat2, LX_AT_FDCWD, oldp,
                                  LX_AT_FDCWD, newp, 0, 0));
}

int fclose(FILE *f) {
    int r = 0;
    if (!f || f == &__ml_stdin || f == &__ml_stdout || f == &__ml_stderr)
        return EOF;
    if (f->kind == 2) {
        /* Finalize the stream, then hand the buffer to the caller. */
        ml_mem_sync(f);
        f->memowned = 0;
    } else if (f->kind == 4) {
        /* Publish the wide buffer to the caller (it owns wbuf after
         * this); the UTF-8 working copy is discarded. */
        ml_mem_sync(f);
        free(f->membuf);
        f->membuf = 0;
        f->memowned = 0;
    } else if (f->kind == 1) {
        ml_mem_sync(f);
    } else {
        r = close(f->fd);
    }
    if (f->tmpname) {
        unlink(f->tmpname);
        free(f->tmpname);
    }
    if (f->memowned) free(f->membuf);
    free(f);
    return r;
}

size_t fread(void *buf, size_t sz, size_t n, FILE *f) {
    size_t want, got = 0;
    ssize_t r;
    if (!f || sz == 0 || n == 0) return 0;
    if (sz > 0 && n > (size_t)-1 / sz) return 0;
    want = sz * n;
    /* Drain pushback first (vfscanf lookahead lives here). */
    while (got < want && f->npb > 0) {
        ((char *)buf)[got++] = f->pb[--f->npb];
    }
    if (f->kind != 0) {
        got += ml_mem_read(f, (char *)buf + got, want - got);
        if (got < want) f->eof = 1;
        return got / sz;
    }
    while (got < want) {
        r = read(f->fd, (char *)buf + got, want - got);
        if (r < 0) {
            f->err = 1;
            break;
        }
        if (r == 0) {
            f->eof = 1;
            break;
        }
        got += (size_t)r;
    }
    return got / sz;
}

size_t fwrite(const void *buf, size_t sz, size_t n, FILE *f) {
    size_t want, got = 0;
    ssize_t r;
    if (!f || sz == 0 || n == 0) return 0;
    if (sz > 0 && n > (size_t)-1 / sz) return 0;
    want = sz * n;
    if (f->kind != 0) return ml_mem_write(f, buf, want) / sz;
    while (got < want) {
        r = write(f->fd, (const char *)buf + got, want - got);
        if (r < 0) {
            f->err = 1;
            break;
        }
        if (r == 0) break;
        got += (size_t)r;
    }
    return got / sz;
}

int fseek(FILE *f, long off, int whence) {
    off_t r;
    if (!f) return -1;
    if (f->kind != 0) {
        long np = 0;
        return ml_mem_seek(f, off, whence, &np);
    }
    r = lseek(f->fd, off, whence);
    if (r < 0) return -1;
    f->eof = 0;
    f->npb = 0;
    return 0;
}

long ftell(FILE *f) {
    off_t r;
    if (!f) return -1;
    if (f->kind != 0) return (long)f->mempos;
    r = lseek(f->fd, 0, SEEK_CUR);
    return (long)r;
}

int fgetpos(FILE *f, fpos_t *pos) {
    long p;
    if (!f || !pos) return -1;
    p = ftell(f);
    if (p < 0) return -1;
    *pos = p;
    return 0;
}

int fsetpos(FILE *f, const fpos_t *pos) {
    if (!f || !pos) return -1;
    return fseek(f, *pos, SEEK_SET);
}

void rewind(FILE *f) {
    if (f) {
        if (f->kind != 0) {
            f->mempos = 0;
            f->eof = 0;
            f->err = 0;
            f->npb = 0;
        } else {
            lseek(f->fd, 0, SEEK_SET);
            f->eof = 0;
            f->err = 0;
            f->npb = 0;
        }
    }
}

int feof(FILE *f) { return f ? f->eof : 1; }

int ferror(FILE *f) { return f ? f->err : 1; }

void clearerr(FILE *f) {
    if (f) {
        f->eof = 0;
        f->err = 0;
        f->npb = 0;
    }
}

int fflush(FILE *f) {
    if (!f) return 0;
    /* Unbuffered fd streams: nothing to flush. Memory streams publish
     * the current pointer/length (open_memstream contract). */
    if (f->kind != 0) ml_mem_sync(f);
    return 0;
}

int fileno(FILE *f) {
    if (!f || f->kind != 0) {
        errno = EBADF;
        return -1;
    }
    return f->fd;
}

int getc(FILE *f) {
    unsigned char c;
    ssize_t r;
    if (!f) return EOF;
    if (f->npb > 0) return (unsigned char)f->pb[--f->npb];
    if (f->kind != 0) return ml_mem_getc(f);
    r = read(f->fd, &c, 1);
    if (r == 1) return c;
    if (r == 0) f->eof = 1;
    else f->err = 1;
    return EOF;
}

int fgetc(FILE *f) { return getc(f); }

int ungetc(int c, FILE *f) {
    if (c == EOF || !f || f->npb >= ML_PBN) return EOF;
    f->pb[f->npb++] = (char)c;
    f->eof = 0;
    return c;
}

int getchar(void) { return getc(stdin); }

char *fgets(char *s, int n, FILE *f) {
    int i = 0, c;
    if (!s || n <= 1 || !f) return 0;
    while (i < n - 1) {
        c = getc(f);
        if (c == EOF) break;
        s[i++] = (char)c;
        if (c == '\n') break;
    }
    s[i] = '\0';
    return i > 0 ? s : 0;
}

ssize_t getdelim(char **line, size_t *n, int delim, FILE *f) {
    size_t pos = 0;
    int c;
    if (!line || !n || !f) {
        errno = EINVAL;
        return -1;
    }
    if (*line == 0 || *n == 0) {
        *n = 128;
        *line = malloc(*n);
        if (!*line) {
            *n = 0;
            errno = ENOMEM;
            return -1;
        }
    }
    for (;;) {
        c = getc(f);
        if (c == EOF) break;
        if (pos + 2 > *n) {
            size_t nn = *n * 2;
            char *nb = realloc(*line, nn);
            if (!nb) {
                errno = ENOMEM;
                return -1;
            }
            *line = nb;
            *n = nn;
        }
        (*line)[pos++] = (char)c;
        if (c == delim) break;
    }
    if (pos == 0) return -1; /* EOF before any char (errno untouched) */
    (*line)[pos] = '\0';
    return (ssize_t)pos;
}

ssize_t getline(char **line, size_t *n, FILE *f) {
    return getdelim(line, n, '\n', f);
}

#endif /* LIBC_STDIO_FILE_H */
