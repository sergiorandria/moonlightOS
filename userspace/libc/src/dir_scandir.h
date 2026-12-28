/*
 * dir_scandir.h - filtered, allocated and sorted directory scan.
 *
 * Verbatim split from dir.c; included only by dir.c in the libc
 * single-TU build. Not standalone: shares kernel dirent layout and
 * directory helpers defined in earlier unity headers.
 */
#ifndef LIBC_DIR_SCANDIR_H
#define LIBC_DIR_SCANDIR_H

int scandir(const char *path, struct dirent ***list,
            int (*sel)(const struct dirent *),
            int (*cmp)(const struct dirent **, const struct dirent **)) {
    DIR *d = opendir(path);
    struct dirent **v = 0;
    size_t n = 0, cap = 0;
    struct dirent *e;
    size_t i, j;
    if (!d) return -1;
    if (list) *list = 0;
    while ((e = readdir(d)) != 0) {
        struct dirent *c;
        if (strcmp(e->d_name, ".") == 0 ||
            strcmp(e->d_name, "..") == 0)
            continue;
        if (sel && !sel(e)) continue;
        if (n == cap) {
            size_t nc = cap ? cap * 2 : 16;
            struct dirent **nv = realloc(v, nc * sizeof(*nv));
            if (!nv) {
                for (i = 0; i < n; i++) free(v[i]);
                free(v);
                closedir(d);
                errno = ENOMEM;
                return -1;
            }
            v = nv;
            cap = nc;
        }
        c = malloc(sizeof(*c));
        if (!c) {
            for (i = 0; i < n; i++) free(v[i]);
            free(v);
            closedir(d);
            errno = ENOMEM;
            return -1;
        }
        *c = *e;
        v[n++] = c;
    }
    closedir(d);
    if (cmp && n > 1) {
        /* Insertion sort (comparison-driven, stable). */
        for (i = 1; i < n; i++) {
            struct dirent *t = v[i];
            j = i;
            while (j > 0 && cmp((const struct dirent **)&v[j - 1],
                                (const struct dirent **)&t) > 0) {
                v[j] = v[j - 1];
                j--;
            }
            v[j] = t;
        }
    }
    if (list) *list = v;
    else {
        for (i = 0; i < n; i++) free(v[i]);
        free(v);
    }
    return (int)n;
}

#endif /* LIBC_DIR_SCANDIR_H */
