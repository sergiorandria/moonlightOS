/*
 * glob_ftw.h - ftw and nftw directory tree walkers.
 *
 * Verbatim split from glob.c; included only by glob.c in the libc
 * single-TU build. Not standalone: shares match helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_GLOB_FTW_H
#define LIBC_GLOB_FTW_H

/* ---- ftw/nftw ---- */

static int ml_ftw_walk(const char *path,
                       int (*fn)(const char *, const struct stat *,
                                 int),
                       int (*fn2)(const char *, const struct stat *,
                                  int, struct FTW *),
                       int flags, int level) {
    struct stat st;
    int type;
    char child[256];
    if (lstat(path, &st) != 0) {
        if (fn) return fn(path, 0, FTW_NS);
        if (fn2) {
            struct FTW f = {0, level};
            return fn2(path, 0, FTW_NS, &f);
        }
        return -1;
    }
    if (S_ISDIR(st.st_mode)) type = FTW_D;
    else if (S_ISLNK(st.st_mode)) type = (flags & FTW_PHYS) ? FTW_SL
                                                           : FTW_F;
    else type = FTW_F;
    if ((flags & FTW_DEPTH) && type == FTW_D) {
        /* Post-order: children first. */
        DIR *d = opendir(path);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) != 0) {
                int r;
                if (strcmp(e->d_name, ".") == 0 ||
                    strcmp(e->d_name, "..") == 0)
                    continue;
                snprintf(child, sizeof(child), "%s/%s", path,
                         e->d_name);
                r = ml_ftw_walk(child, fn, fn2, flags, level + 1);
                if (r != 0) {
                    closedir(d);
                    return r;
                }
            }
            closedir(d);
        }
        type = FTW_DP;
    }
    if (fn) {
        int r = fn(path, &st, type);
        if (r != 0) return r;
    } else if (fn2) {
        struct FTW f;
        f.base = 0;
        {
            const char *p = path;
            const char *q;
            for (q = path; *q; q++)
                if (*q == '/') p = q + 1;
            f.base = (int)(p - path);
        }
        f.level = level;
        {
            int r = fn2(path, &st, type, &f);
            if (r != 0) return r;
        }
    }
    if (!((flags & FTW_DEPTH)) && type == FTW_D) {
        DIR *d = opendir(path);
        if (!d) {
            if (fn) return fn(path, &st, FTW_DNR);
            if (fn2) {
                struct FTW f = {0, level};
                return fn2(path, &st, FTW_DNR, &f);
            }
            return -1;
        }
        {
            struct dirent *e;
            while ((e = readdir(d)) != 0) {
                int r;
                if (strcmp(e->d_name, ".") == 0 ||
                    strcmp(e->d_name, "..") == 0)
                    continue;
                snprintf(child, sizeof(child), "%s/%s", path,
                         e->d_name);
                r = ml_ftw_walk(child, fn, fn2, flags, level + 1);
                if (r != 0) {
                    closedir(d);
                    return r;
                }
            }
        }
        closedir(d);
    }
    return 0;
}

int ftw(const char *path, int (*fn)(const char *f,
                                    const struct stat *st, int type),
        int nfds) {
    (void)nfds;
    if (!path || !fn) {
        errno = EINVAL;
        return -1;
    }
    return ml_ftw_walk(path, fn, 0, FTW_PHYS, 0);
}

int nftw(const char *path,
         int (*fn)(const char *f, const struct stat *st, int type,
                   struct FTW *ftw),
         int nfds, int flags) {
    (void)nfds;
    if (!path || !fn) {
        errno = EINVAL;
        return -1;
    }
    return ml_ftw_walk(path, 0, fn, flags, 0);
}


#endif /* LIBC_GLOB_FTW_H */
