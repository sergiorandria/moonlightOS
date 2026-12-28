/*
 * glob_wordexp.h - wordexp parameter and field expansion.
 *
 * Verbatim split from glob.c; included only by glob.c in the libc
 * single-TU build. Not standalone: shares match helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_GLOB_WORDEXP_H
#define LIBC_GLOB_WORDEXP_H

/* ---- wordexp ---- */

int wordexp(const char *s, wordexp_t *w, int flags) {
    const char *p;
    char field[256];
    size_t flen = 0;
    int fields = 0;
    char **v = 0;
    size_t n = 0, cap = 0;
    if (!s || !w) return WRDE_SYNTAX;
    if (flags & ~(WRDE_APPEND | WRDE_DOOFFS | WRDE_SHOWERR | WRDE_REUSE |
                  WRDE_NOCMD | WRDE_UNDEF))
        return WRDE_SYNTAX;
    if (!(flags & (WRDE_APPEND | WRDE_REUSE))) {
        w->we_wordc = 0;
        w->we_wordv = 0;
        if (!(flags & WRDE_DOOFFS)) w->we_offs = 0;
    }
    if ((flags & (WRDE_APPEND | WRDE_REUSE)) && w->we_wordv) {
        /* Append after existing words: adopt the old strings into a
         * fresh build vector (offs slots are re-added at the end). */
        size_t i;
        n = w->we_wordc;
        cap = n + 8;
        v = malloc(cap * sizeof(*v));
        if (!v) return WRDE_NOSPACE;
        for (i = 0; i < n; i++) v[i] = w->we_wordv[w->we_offs + i];
        free(w->we_wordv);
        w->we_wordv = 0;
    } else {
        v = 0;
        n = 0;
        cap = 0;
    }
    p = s;
    while (*p) {
        char *f;
        while (*p == ' ' || *p == '\t' || *p == '\n') p++;
        if (!*p) break;
        flen = 0;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n') {
            if (*p == '\\' && p[1]) {
                p++;
                if (flen + 1 >= sizeof(field)) return WRDE_NOSPACE;
                field[flen++] = *p++;
            } else if (*p == '\'') {
                p++;
                while (*p && *p != '\'') {
                    if (flen + 1 >= sizeof(field))
                        return WRDE_NOSPACE;
                    field[flen++] = *p++;
                }
                if (*p == '\'') p++;
                else return WRDE_SYNTAX;
            } else if (*p == '"') {
                p++;
                while (*p && *p != '"') {
                    if (*p == '\\' && p[1]) p++;
                    else if (*p == '$' || *p == '`')
                        return WRDE_CMDSUB;
                    if (flen + 1 >= sizeof(field))
                        return WRDE_NOSPACE;
                    field[flen++] = *p++;
                }
                if (*p == '"') p++;
                else return WRDE_SYNTAX;
            } else if (*p == '~' && flen == 0) {
                /* Tilde expansion: ~/ -> / (single root). */
                const char *h = "/";
                p++;
                while (*h) {
                    if (flen + 1 >= sizeof(field))
                        return WRDE_NOSPACE;
                    field[flen++] = *h++;
                }
            } else if (*p == '$') {
                /* Parameter expansion only (no command subst). */
                const char *name;
                char nbuf[64];
                size_t nl = 0;
                const char *val = 0;
                p++;
                if (*p == '(' || *p == '`') return WRDE_CMDSUB;
                if (*p == '{') {
                    p++;
                    while (*p && *p != '}' && nl + 1 < sizeof(nbuf))
                        nbuf[nl++] = *p++;
                    if (*p != '}') return WRDE_SYNTAX;
                    p++;
                } else {
                    while ((*p >= 'A' && *p <= 'Z') ||
                           (*p >= 'a' && *p <= 'z') ||
                           (*p >= '0' && *p <= '9') || *p == '_') {
                        if (nl + 1 >= sizeof(nbuf)) return WRDE_NOSPACE;
                        nbuf[nl++] = *p++;
                    }
                }
                nbuf[nl] = '\0';
                name = nbuf;
                val = getenv(name);
                if (!val) {
                    if (flags & WRDE_UNDEF) return WRDE_BADVAL;
                    val = "";
                }
                while (*val) {
                    if (flen + 1 >= sizeof(field))
                        return WRDE_NOSPACE;
                    field[flen++] = *val++;
                }
            } else if (*p == '`') {
                return WRDE_CMDSUB;
            } else {
                if (*p == '*' || *p == '?' || *p == '[') {
                    /* Glob metachars pass through; expansion is the
                     * caller's glob() step (documented). */
                }
                if (flen + 1 >= sizeof(field)) return WRDE_NOSPACE;
                field[flen++] = *p++;
            }
        }
        field[flen] = '\0';
        if (n == cap) {
            size_t nc = cap ? cap * 2 : 8;
            char **nv = realloc(v, nc * sizeof(*nv));
            if (!nv) {
                size_t i;
                for (i = 0; i < n; i++) free(v[i]);
                free(v);
                return WRDE_NOSPACE;
            }
            v = nv;
            cap = nc;
        }
        f = malloc(flen + 1);
        if (!f) {
            size_t i;
            for (i = 0; i < n; i++) free(v[i]);
            free(v);
            return WRDE_NOSPACE;
        }
        memcpy(f, field, flen + 1);
        v[n] = f;
        n++;
        fields++;
    }
    {
        /* Final vector with offs leading NULLs. */
        size_t i;
        char **fv = malloc((w->we_offs + n + 1) * sizeof(*fv));
        if (!fv) {
            for (i = 0; i < n; i++) free(v[i]);
            free(v);
            return WRDE_NOSPACE;
        }
        for (i = 0; i < w->we_offs; i++) fv[i] = 0;
        for (i = 0; i < n; i++) fv[w->we_offs + i] = v[i];
        fv[w->we_offs + n] = 0;
        free(v);
        w->we_wordv = fv;
    }
    w->we_wordc = n;
    (void)fields;
    return 0;
}

void wordfree(wordexp_t *w) {
    size_t i;
    if (!w || !w->we_wordv) return;
    for (i = 0; i < w->we_offs + w->we_wordc; i++)
        free(w->we_wordv[i]);
    free(w->we_wordv);
    w->we_wordv = 0;
    w->we_wordc = 0;
}

#endif /* LIBC_GLOB_WORDEXP_H */
