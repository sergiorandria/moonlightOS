/*
 * fts_open.h - open, close and traversal option setters.
 *
 * Verbatim split from fts.c; included only by fts.c in the libc
 * single-TU build. Not standalone: shares traversal state and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_FTS_OPEN_H
#define LIBC_FTS_OPEN_H

FTS *fts_open(char *const *paths, int options,
              int (*cmp)(const FTSENT **, const FTSENT **)) {
    FTS *f;
    int n = 0, i;
    if (!paths || !paths[0]) {
        errno = EINVAL;
        return 0;
    }
    while (paths[n]) n++;
    f = calloc(1, sizeof(*f));
    if (!f) return 0;
    f->options = options ? options : FTS_PHYSICAL;
    f->cmp = cmp;
    f->roots = calloc((size_t)n, sizeof(char *));
    if (!f->roots) {
        free(f);
        return 0;
    }
    for (i = 0; i < n; i++) {
        f->roots[i] = strdup(paths[i]);
        if (!f->roots[i]) {
            while (--i >= 0) free(f->roots[i]);
            free(f->roots);
            free(f);
            errno = ENOMEM;
            return 0;
        }
    }
    f->nroot = n;
    return f;
}

int fts_close(FTS *f) {
    int i;
    if (!f) {
        errno = EINVAL;
        return -1;
    }
    while (f->depth > 0) {
        f->depth--;
        if (f->stack[f->depth].d) closedir(f->stack[f->depth].d);
        free(f->stack[f->depth].path);
    }
    for (i = 0; i < f->nroot; i++) free(f->roots[i]);
    free(f->roots);
    free(f->stack);
    free(f->adev);
    free(f->aino);
    free(f->kids);
    free(f->kid_paths);
    free(f->kid_stats);
    free(f);
    return 0;
}

int fts_set(FTS *f, FTSENT *e, int instr) {
    (void)e;
    if (!f) {
        errno = EINVAL;
        return -1;
    }
    if (instr == FTS_SKIP) f->skip_next = 1;
    else if (instr == FTS_FOLLOW) f->options |= FTS_COMFOLLOW;
    else if (instr != FTS_AGAIN && instr != FTS_NOINSTR) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

#endif /* LIBC_FTS_OPEN_H */
