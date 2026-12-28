/*
 * fts_children.h - directory child snapshot and sorting.
 *
 * Verbatim split from fts.c; included only by fts.c in the libc
 * single-TU build. Not standalone: shares traversal state and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_FTS_CHILDREN_H
#define LIBC_FTS_CHILDREN_H

FTSENT *fts_children(FTS *f, int instr) {
    DIR *d;
    const char *base;
    struct dirent *e;
    int n = 0, i, j, cap = 0;
    char (*paths)[256] = 0;
    (void)instr;
    if (!f || f->depth == 0) {
        errno = EINVAL;
        return 0;
    }
    d = f->stack[f->depth - 1].d;
    base = f->stack[f->depth - 1].path;
    rewinddir(d);
    /* Collect names (bounded at 256). */
    paths = calloc(256, sizeof(*paths));
    if (!paths) return 0;
    while ((e = readdir(d)) != 0 && n < 256) {
        if (!(f->options & FTS_SEEDOT) && ml_is_dot(e->d_name))
            continue;
        strncpy(paths[n], e->d_name, sizeof(paths[n]) - 1);
        n++;
    }
    rewinddir(d);
    if (n == 0) {
        free(paths);
        return 0;
    }
    free(f->kids);
    free(f->kid_paths);
    free(f->kid_stats);
    f->kids = calloc((size_t)n, sizeof(FTSENT));
    f->kid_paths = calloc((size_t)n, 512);
    f->kid_stats = calloc((size_t)n, sizeof(struct stat));
    if (!f->kids || !f->kid_paths || !f->kid_stats) {
        free(paths);
        return 0;
    }
    cap = n;
    for (i = 0; i < n; i++) {
        char full[512];
        FTSENT *k = &f->kids[i];
        char *dst = f->kid_paths + (size_t)i * 512;
        ml_join(full, sizeof(full), base, paths[i]);
        strncpy(dst, full, 511);
        k->fts_path = dst;
        k->fts_accpath = dst;
        {
            const char *b = strrchr(dst, '/');
            k->fts_name = b ? b + 1 : dst;
        }
        k->fts_level = f->stack[f->depth - 1].level + 1;
        if (ml_stat_path(f, full, &f->kid_stats[i]) == 0) {
            k->fts_statp = &f->kid_stats[i];
            if (S_ISDIR(f->kid_stats[i].st_mode)) k->fts_info = FTS_D;
            else if (S_ISLNK(f->kid_stats[i].st_mode))
                k->fts_info = FTS_SL;
            else if (S_ISREG(f->kid_stats[i].st_mode))
                k->fts_info = FTS_F;
            else k->fts_info = FTS_DEFAULT;
        } else {
            k->fts_statp = 0;
            k->fts_info = FTS_NS;
        }
        k->fts_link = (i + 1 < n) ? &f->kids[i + 1] : 0;
        k->fts_parent = 0;
        k->fts_pointer = 0;
        k->fts_number = 0;
        (void)cap;
    }
    free(paths);
    if (f->cmp && n > 1) {
        for (i = 1; i < n; i++) {
            FTSENT t = f->kids[i];
            const char *tp = t.fts_path, *tn = t.fts_name;
            struct stat *tsp = t.fts_statp;
            j = i;
            while (j > 0) {
                const FTSENT *a = &f->kids[j - 1];
                const FTSENT *b = &t;
                if (f->cmp(&a, &b) <= 0) break;
                f->kids[j] = f->kids[j - 1];
                j--;
            }
            f->kids[j] = t;
            /* repair moved string pointers */
            f->kids[j].fts_path =
                f->kid_paths + (size_t)j * 512;
            f->kids[j].fts_accpath = f->kids[j].fts_path;
            {
                const char *b2 =
                    strrchr(f->kids[j].fts_path, '/');
                f->kids[j].fts_name =
                    b2 ? b2 + 1 : f->kids[j].fts_path;
                (void)tp;
                (void)tn;
                (void)tsp;
            }
        }
        /* stats array no longer matches after sort: re-resolve */
        for (i = 0; i < n; i++) {
            if (ml_stat_path(f, f->kids[i].fts_path,
                             &f->kid_stats[i]) == 0)
                f->kids[i].fts_statp = &f->kid_stats[i];
            else
                f->kids[i].fts_statp = 0;
            f->kids[i].fts_link =
                (i + 1 < n) ? &f->kids[i + 1] : 0;
        }
    }
    f->nkids = n;
    return &f->kids[0];
}

#endif /* LIBC_FTS_CHILDREN_H */
