/*
 * glob_glob.h - glob expansion, sorting and globfree.
 *
 * Verbatim split from glob.c; included only by glob.c in the libc
 * single-TU build. Not standalone: shares match helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_GLOB_GLOB_H
#define LIBC_GLOB_GLOB_H

/* ---- glob ---- */

static int ml_has_meta(const char *s, int noesc) {
    while (*s) {
        if (*s == '*' || *s == '?' || *s == '[') return 1;
        if (*s == '\\' && !noesc && s[1]) s++;
        s++;
    }
    return 0;
}

static int ml_glob_add(glob_t *g, const char *s, int mark_dir) {
    char *c;
    size_t need = strlen(s) + (mark_dir ? 2 : 1);
    char **nv;
    if (g->gl_pathc >= 1000) {
        errno = ENOMEM;
        return -1;
    }
    c = malloc(need);
    if (!c) {
        errno = ENOMEM;
        return -1;
    }
    memcpy(c, s, strlen(s) + 1);
    if (mark_dir) {
        c[strlen(s)] = '/';
        c[strlen(s) + 1] = '\0';
    }
    nv = realloc(g->gl_pathv,
                 (g->gl_pathc + g->gl_offs + 1) * sizeof(*nv));
    if (!nv) {
        free(c);
        errno = ENOMEM;
        return -1;
    }
    g->gl_pathv = nv;
    nv[g->gl_offs + g->gl_pathc] = c;
    g->gl_pathc++;
    nv[g->gl_offs + g->gl_pathc] = 0;
    return 0;
}

static int ml_glob_dir(const char *pat, int flags, glob_t *g,
                       int (*err)(const char *, int)) {
    int use_alt = (flags & GLOB_ALTDIRFUNC) && g->gl_opendir &&
                  g->gl_readdir && g->gl_closedir;
    int fnflags = (flags & GLOB_PERIOD) ? 0 : FNM_PERIOD;
    int nmatch = 0;
    if (use_alt) {
        void *d = g->gl_opendir(".");
        struct dirent *e;
        if (!d) {
            if (err) err(".", errno);
            if (flags & GLOB_ERR) return GLOB_ABORTED;
            return 0;
        }
        while ((e = g->gl_readdir(d)) != 0) {
            if (strcmp(e->d_name, ".") == 0 ||
                strcmp(e->d_name, "..") == 0)
                continue;
            if (e->d_name[0] == '.' && pat[0] != '.') continue;
            if (fnmatch(pat, e->d_name, fnflags) != 0) continue;
            {
                int is_dir = e->d_type == DT_DIR;
                if (e->d_type == DT_UNKNOWN && g->gl_stat) {
                    struct stat st;
                    if (g->gl_stat(e->d_name, &st) == 0)
                        is_dir = S_ISDIR(st.st_mode);
                }
                if (ml_glob_add(g, e->d_name,
                                is_dir && (flags & GLOB_MARK)) != 0) {
                    g->gl_closedir(d);
                    return GLOB_NOSPACE;
                }
                nmatch++;
            }
        }
        g->gl_closedir(d);
        return nmatch;
    }
    {
        DIR *d = opendir(".");
        struct dirent *e;
        if (!d) {
            if (err) err(".", errno);
            if (flags & GLOB_ERR) return GLOB_ABORTED;
            return 0;
        }
        while ((e = readdir(d)) != 0) {
            if (strcmp(e->d_name, ".") == 0 ||
                strcmp(e->d_name, "..") == 0)
                continue;
            if (e->d_name[0] == '.' && pat[0] != '.') continue;
            if (fnmatch(pat, e->d_name, fnflags) != 0) continue;
            {
                int is_dir = e->d_type == DT_DIR;
                if (ml_glob_add(g, e->d_name,
                                is_dir && (flags & GLOB_MARK)) != 0) {
                    closedir(d);
                    return GLOB_NOSPACE;
                }
                nmatch++;
            }
        }
        closedir(d);
        return nmatch;
    }
}

int glob(const char *pat, int flags,
         int (*err)(const char *path, int err), glob_t *g) {
    int noesc = (flags & GLOB_NOESCAPE) != 0;
    if (!pat || !g) {
        errno = EINVAL;
        return GLOB_ABORTED;
    }
    if (!(flags & GLOB_APPEND)) {
        g->gl_pathc = 0;
        g->gl_pathv = 0;
        if (!(flags & GLOB_DOOFFS)) g->gl_offs = 0;
        else {
            size_t i;
            g->gl_pathv = calloc(g->gl_offs + 1, sizeof(char *));
            if (!g->gl_pathv && g->gl_offs) {
                errno = ENOMEM;
                return GLOB_NOSPACE;
            }
            for (i = 0; i < g->gl_offs; i++) g->gl_pathv[i] = 0;
        }
    }
    if (!ml_has_meta(pat, noesc)) {
        /* Literal: include iff it exists (NOMAGIC: always include). */
        if ((flags & GLOB_NOMAGIC) || access(pat, F_OK) == 0)
            return ml_glob_add(g, pat, 0) == 0 ? 0 : GLOB_NOSPACE;
        if (flags & GLOB_NOCHECK)
            return ml_glob_add(g, pat, 0) == 0 ? 0 : GLOB_NOSPACE;
        return g->gl_pathc > 0 ? 0 : GLOB_NOMATCH;
    }
    /* Brace expansion {a,b,c} (first top-level group only per pass;
     * recursion handles nesting). */
    if (flags & GLOB_BRACE) {
        const char *open = 0, *p = pat;
        int depth = 0;
        while (*p) {
            if (*p == '\\' && p[1]) {
                p += 2;
                continue;
            }
            if (*p == '{' && depth++ == 0) open = p;
            else if (*p == '}') {
                if (--depth == 0) break;
                if (depth < 0) {
                    depth = 0;
                    open = 0;
                }
            }
            p++;
        }
        if (open && *p == '}') {
            /* Split open+1..p at top-level commas and recurse. */
            const char *start = open + 1;
            const char *q = start;
            int d2 = 0, rc = 0, any = 0;
            char pre[256], alt[256], post[256];
            size_t prelen = (size_t)(open - pat);
            if (prelen >= sizeof(pre)) {
                errno = ENAMETOOLONG;
                return GLOB_ABORTED;
            }
            memcpy(pre, pat, prelen);
            pre[prelen] = '\0';
            strncpy(post, p + 1, sizeof(post) - 1);
            post[sizeof(post) - 1] = '\0';
            for (;;) {
                int is_end = (*q == '\0' || q == p);
                if (!is_end) {
                    if (*q == '\\' && q[1]) {
                        q += 2;
                        continue;
                    }
                    if (*q == '{') d2++;
                    else if (*q == '}') d2--;
                    else if (*q == ',' && d2 == 0) {
                        size_t n = (size_t)(q - start);
                        char exp[768];
                        if (n >= sizeof(alt)) {
                            errno = ENAMETOOLONG;
                            return GLOB_ABORTED;
                        }
                        memcpy(alt, start, n);
                        alt[n] = '\0';
                        if (strlen(pre) + n + strlen(post) >=
                            sizeof(exp)) {
                            errno = ENAMETOOLONG;
                            return GLOB_ABORTED;
                        }
                        strcpy(exp, pre);
                        strcat(exp, alt);
                        strcat(exp, post);
                        rc = glob(exp, flags & ~GLOB_BRACE, err, g);
                        if (rc != 0 && rc != GLOB_NOMATCH) return rc;
                        if (rc == 0) any = 1;
                        start = q + 1;
                    }
                    q++;
                    continue;
                }
                {
                    size_t n = (size_t)(q - start);
                    char exp[768];
                    if (n >= sizeof(alt)) {
                        errno = ENAMETOOLONG;
                        return GLOB_ABORTED;
                    }
                    memcpy(alt, start, n);
                    alt[n] = '\0';
                    if (strlen(pre) + n + strlen(post) >= sizeof(exp)) {
                        errno = ENAMETOOLONG;
                        return GLOB_ABORTED;
                    }
                    strcpy(exp, pre);
                    strcat(exp, alt);
                    strcat(exp, post);
                    rc = glob(exp, flags & ~GLOB_BRACE, err, g);
                    if (rc != 0 && rc != GLOB_NOMATCH) return rc;
                    if (rc == 0) any = 1;
                    return any ? 0
                               : (g->gl_pathc > 0 ? 0 : GLOB_NOMATCH);
                }
            }
        }
    }
    /* Tilde expansion: ~/... and ~user/... */
    if ((flags & (GLOB_TILDE | GLOB_TILDE_CHECK)) && pat[0] == '~') {
        char exp[512];
        const char *rest = pat + 1;
        const char *home = 0;
        char ubuf[64];
        size_t i = 0;
        while (rest[i] && rest[i] != '/') i++;
        if (i == 0) {
            home = getenv("HOME");
            if (!home) {
                struct passwd *pw = getpwuid(getuid());
                if (pw) home = pw->pw_dir;
            }
            if (!home) {
                if (flags & GLOB_TILDE_CHECK) return GLOB_NOMATCH;
                goto no_tilde;
            }
        } else {
            struct passwd *pw;
            if (i >= sizeof(ubuf)) {
                errno = ENAMETOOLONG;
                return GLOB_ABORTED;
            }
            memcpy(ubuf, rest, i);
            ubuf[i] = '\0';
            pw = getpwnam(ubuf);
            if (!pw) {
                if (flags & GLOB_TILDE_CHECK) return GLOB_NOMATCH;
                goto no_tilde;
            }
            home = pw->pw_dir;
        }
        if (strlen(home) + strlen(rest + i) >= sizeof(exp)) {
            errno = ENAMETOOLONG;
            return GLOB_ABORTED;
        }
        strcpy(exp, home);
        strcat(exp, rest + i);
        return glob(exp, flags & ~(GLOB_TILDE | GLOB_TILDE_CHECK), err,
                    g);
    no_tilde:;
    }
    /* Flat namespace: patterns with '/' can never match (VFS names
     * carry no slashes); only the basename is significant. */
    {
        const char *base = pat;
        const char *p;
        for (p = pat; *p; p++)
            if (*p == '/') base = p + 1;
        if (base != pat) {
            /* A directory prefix is required to exist. */
            char dir[256];
            size_t n = (size_t)(base - pat);
            if (n >= sizeof(dir)) {
                errno = ENAMETOOLONG;
                return GLOB_ABORTED;
            }
            memcpy(dir, pat, n);
            dir[n] = '\0';
            if (access(n > 0 ? dir : ".", F_OK) != 0) {
                if (flags & GLOB_NOCHECK)
                    return ml_glob_add(g, pat, 0) == 0 ? 0
                                                       : GLOB_NOSPACE;
                return g->gl_pathc > 0 ? 0 : GLOB_NOMATCH;
            }
        }
        {
            int r = ml_glob_dir(base, flags, g, err);
            if (r < 0) return r;
            if (r == 0 && g->gl_pathc == 0) {
                if (flags & GLOB_NOCHECK)
                    return ml_glob_add(g, pat, 0) == 0 ? 0
                                                       : GLOB_NOSPACE;
                return GLOB_NOMATCH;
            }
        }
    }
    if (!(flags & GLOB_NOSORT) && g->gl_pathc > 1) {
        size_t i, j, base = g->gl_offs;
        for (i = base + 1; i < base + g->gl_pathc; i++) {
            char *t = g->gl_pathv[i];
            j = i;
            while (j > base &&
                   strcmp(g->gl_pathv[j - 1], t) > 0) {
                g->gl_pathv[j] = g->gl_pathv[j - 1];
                j--;
            }
            g->gl_pathv[j] = t;
        }
    }
    return 0;
}

void globfree(glob_t *g) {
    size_t i;
    if (!g || !g->gl_pathv) return;
    for (i = 0; i < g->gl_offs + g->gl_pathc; i++)
        free(g->gl_pathv[i]);
    free(g->gl_pathv);
    g->gl_pathv = 0;
    g->gl_pathc = 0;
}


#endif /* LIBC_GLOB_GLOB_H */
