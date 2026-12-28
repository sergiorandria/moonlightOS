/*
 * fts_read.h - preorder file-tree traversal.
 *
 * Verbatim split from fts.c; included only by fts.c in the libc
 * single-TU build. Not standalone: shares traversal state and
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_FTS_READ_H
#define LIBC_FTS_READ_H

FTSENT *fts_read(FTS *f) {
    if (!f) return 0;
    /* Roots first. */
    if (f->rpos < f->nroot) {
        const char *rp = f->roots[f->rpos++];
        struct stat st;
        int nostat = (f->options & FTS_NOSTAT) != 0;
        if (!nostat && ml_stat_path(f, rp, &st) != 0)
            return ml_emit(f, rp, 0, FTS_NS, 0);
        if (!nostat && S_ISDIR(st.st_mode) &&
            !(S_ISLNK(st.st_mode) &&
              (f->options & FTS_PHYSICAL) &&
              !(f->options & FTS_COMFOLLOW))) {
            DIR *d;
            if (ml_on_cycle(f, st.st_dev, st.st_ino))
                return ml_emit(f, rp, 0, FTS_DC, &st);
            d = opendir(rp);
            if (!d) return ml_emit(f, rp, 0, FTS_DNR, &st);
            if (ml_push_anc(f, st.st_dev, st.st_ino) != 0 ||
                ml_push_frame(f, d, rp, &st, 0) != 0) {
                closedir(d);
                return ml_emit(f, rp, 0, FTS_ERR, &st);
            }
            return ml_emit(f, rp, 0, FTS_D, &st);
        }
        if (nostat) return ml_emit(f, rp, 0, FTS_NSOK, 0);
        if (S_ISLNK(st.st_mode)) {
            struct stat tst;
            if (stat(rp, &tst) != 0)
                return ml_emit(f, rp, 0, FTS_SLNONE, &st);
            return ml_emit(f, rp, 0, FTS_SL, &st);
        }
        if (S_ISREG(st.st_mode)) return ml_emit(f, rp, 0, FTS_F, &st);
        return ml_emit(f, rp, 0, FTS_DEFAULT, &st);
    }
    /* Walk the stack. */
    for (;;) {
        DIR *d;
        const char *base;
        int level;
        struct dirent *e;
        if (f->depth == 0) return 0;
        d = f->stack[f->depth - 1].d;
        base = f->stack[f->depth - 1].path;
        level = f->stack[f->depth - 1].level + 1;
        if (f->skip_next) {
            char dp[512];
            struct stat dst;
            f->skip_next = 0;
            strncpy(dp, base, sizeof(dp) - 1);
            dp[sizeof(dp) - 1] = '\0';
            dst = f->stack[f->depth - 1].st;
            closedir(d);
            free(f->stack[f->depth - 1].path);
            f->depth--;
            if (f->anc_n > 0) f->anc_n--;
            return ml_emit(f, dp, level - 1, FTS_DP, &dst);
        }
        e = readdir(d);
        if (!e) {
            char dp[512];
            struct stat dst;
            strncpy(dp, base, sizeof(dp) - 1);
            dp[sizeof(dp) - 1] = '\0';
            dst = f->stack[f->depth - 1].st;
            closedir(d);
            free(f->stack[f->depth - 1].path);
            f->depth--;
            if (f->anc_n > 0) f->anc_n--;
            return ml_emit(f, dp, level - 1, FTS_DP, &dst);
        }
        if (!(f->options & FTS_SEEDOT) && ml_is_dot(e->d_name))
            continue;
        {
            char full[512];
            struct stat st;
            int nostat = (f->options & FTS_NOSTAT) != 0;
            int islink = 0;
            ml_join(full, sizeof(full), base, e->d_name);
            if (!nostat && ml_stat_path(f, full, &st) != 0)
                return ml_emit(f, full, level, FTS_NS, 0);
            if (!nostat) {
                struct stat lst;
                if (lstat(full, &lst) == 0 && S_ISLNK(lst.st_mode))
                    islink = 1;
            }
            if (!nostat && S_ISDIR(st.st_mode) &&
                !(islink && (f->options & FTS_PHYSICAL) &&
                  !(f->options & FTS_COMFOLLOW))) {
                DIR *nd;
                if ((f->options & FTS_XDEV) && f->anc_n > 0 &&
                    st.st_dev != f->adev[0])
                    return ml_emit(f, full, level, FTS_D, &st);
                if (ml_on_cycle(f, st.st_dev, st.st_ino))
                    return ml_emit(f, full, level, FTS_DC, &st);
                nd = opendir(full);
                if (!nd)
                    return ml_emit(f, full, level, FTS_DNR, &st);
                if (ml_push_anc(f, st.st_dev, st.st_ino) != 0 ||
                    ml_push_frame(f, nd, full, &st, level) != 0) {
                    closedir(nd);
                    return ml_emit(f, full, level, FTS_ERR, &st);
                }
                return ml_emit(f, full, level, FTS_D, &st);
            }
            if (nostat) return ml_emit(f, full, level, FTS_NSOK, 0);
            if (islink || S_ISLNK(st.st_mode)) {
                struct stat tst;
                if (stat(full, &tst) != 0)
                    return ml_emit(f, full, level, FTS_SLNONE, &st);
                return ml_emit(f, full, level, FTS_SL, &st);
            }
            if (S_ISREG(st.st_mode))
                return ml_emit(f, full, level, FTS_F, &st);
            return ml_emit(f, full, level, FTS_DEFAULT, &st);
        }
    }
}

#endif /* LIBC_FTS_READ_H */
