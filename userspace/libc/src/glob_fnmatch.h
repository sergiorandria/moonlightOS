/*
 * glob_fnmatch.h - fnmatch pattern matching with recursion bound.
 *
 * Verbatim split from glob.c; included only by glob.c in the libc
 * single-TU build. Not standalone: shares match helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_GLOB_FNMATCH_H
#define LIBC_GLOB_FNMATCH_H

/* ---- fnmatch ---- */

/* Forward: extglob groups (defined below, used by ml_fn_match). */
static int ml_ext_group(const char *pat, const char *s, int flags,
                        int pathname, int period, int nest);
static int ml_fn_match(const char *pat, const char *s, int flags,
                       int pathname, int period, int depth);

static int ml_fn_class(const char **pp, int c, int nocase) {
    const char *p = *pp;
    int negate = 0, hit = 0;
    if (*p == '!') {
        negate = 1;
        p++;
    }
    if (*p == ']') {
        int cc = nocase ? tolower((unsigned char)c) : c;
        if (cc == ']') hit = 1;
        p++;
    }
    while (*p && *p != ']') {
        int lo, hi;
        if (*p == '\\' && p[1]) p++;
        lo = (unsigned char)*p++;
        if (*p == '-' && p[1] && p[1] != ']') {
            p++;
            if (*p == '\\' && p[1]) p++;
            hi = (unsigned char)*p++;
        } else {
            hi = lo;
        }
        {
            int cc = nocase ? tolower((unsigned char)c) : c;
            int a = nocase ? tolower(lo) : lo;
            int b = nocase ? tolower(hi) : hi;
            if (cc >= a && cc <= b) hit = 1;
        }
    }
    if (*p == ']') p++;
    *pp = p;
    return negate ? !hit : hit;
}

/* Recursion bound: star/group nesting in a hostile pattern must not
 * exhaust a 4-16K service stack. Past the cap the match fails closed
 * (FNM_NOMATCH), never crashes. */
#define ML_FN_DEPTH_MAX 32

static int ml_fn_match(const char *pat, const char *s, int flags,
                       int pathname, int period, int depth) {
    int nocase;
    if (depth > ML_FN_DEPTH_MAX) return FNM_NOMATCH;
    nocase = (flags & FNM_NOCASE) != 0;
    int noesc = (flags & FNM_NOESCAPE) != 0;
    const char *ps = s;
    int first = 1;
    while (*pat) {
        if ((flags & FNM_EXTMATCH) &&
            (*pat == '?' || *pat == '*' || *pat == '+' || *pat == '@' ||
             *pat == '!') &&
            pat[1] == '(') {
            int r = ml_ext_group(pat, s, flags, pathname, period, depth);
            if (r != -1) return r;
            /* Unbalanced: fall through and match literally. */
        }
        {
            char c = *pat++;
        if (c == '*') {
            const char *pp = pat;
            while (*pp == '*') pp++;
            pat = pp;
            if (!*pat) {
                /* Trailing *: match rest (respecting pathname/period). */
                if (pathname) {
                    if (strchr(s, '/')) return FNM_NOMATCH;
                    if (period && *s == '.' && first) {
                        if (strcmp(s, ".") == 0 ||
                            strcmp(s, "..") == 0)
                            return FNM_NOMATCH;
                    }
                }
                if (period && *s == '.' && first) return FNM_NOMATCH;
                return FNM_MATCH;
            }
            while (*s) {
                if (pathname && *s == '/') break;
                if (period && *s == '.' && s == ps && first) break;
                if (ml_fn_match(pat, s, flags, pathname, 0, depth + 1) ==
                    FNM_MATCH)
                    return FNM_MATCH;
                s++;
            }
            return ml_fn_match(pat, s, flags, pathname, 0, depth + 1);
        }
        if (*s == '\0') return FNM_NOMATCH;
        if (pathname && c == '/' && *s != '/') return FNM_NOMATCH;
        if (pathname && *s == '/' && c != '/') {
            if (c != '?' && c != '[') return FNM_NOMATCH;
        }
        if (period && *s == '.' && first &&
            (c != '.' && c != '\\')) {
            if (s == ps || (pathname && *(s - 1) == '/'))
                return FNM_NOMATCH;
        }
        first = 0;
        if (c == '?') {
            if (pathname && *s == '/') return FNM_NOMATCH;
            s++;
        } else if (c == '[') {
            const char *pp = pat;
            int cc = (unsigned char)*s;
            if (!ml_fn_class(&pp, cc, nocase)) return FNM_NOMATCH;
            pat = pp;
            if (pathname && cc == '/') return FNM_NOMATCH;
            s++;
        } else if (c == '\\' && !noesc) {
            char n = *pat++;
            int a = nocase ? tolower((unsigned char)n) : n;
            int b = nocase ? tolower((unsigned char)*s) : *s;
            if (!n || a != b) return FNM_NOMATCH;
            s++;
        } else {
            int a = nocase ? tolower((unsigned char)c) : c;
            int b = nocase ? tolower((unsigned char)*s) : *s;
            if (a != b) return FNM_NOMATCH;
            s++;
        }
        if (pathname && *(s - 1) == '/') first = 1;
        }
    }
    return *s == '\0' ? FNM_MATCH : FNM_NOMATCH;
}

int fnmatch(const char *pat, const char *s, int flags) {
    int r;
    if (!pat || !s) {
        errno = EINVAL;
        return FNM_NOMATCH;
    }
    r = ml_fn_match(pat, s, flags, (flags & FNM_PATHNAME) != 0,
                    (flags & FNM_PERIOD) != 0, 0);
    if (r == FNM_MATCH) return r;
    if (flags & FNM_LEADING_DIR) {
        /* Match pat against each leading directory prefix of s. */
        const char *p = s;
        char pre[256];
        while (*p) {
            size_t n;
            if (*p != '/') {
                p++;
                continue;
            }
            n = (size_t)(p - s);
            if (n >= sizeof(pre)) return FNM_NOMATCH;
            memcpy(pre, s, n);
            pre[n] = '\0';
            if (ml_fn_match(pat, pre, flags & ~FNM_LEADING_DIR,
                            (flags & FNM_PATHNAME) != 0,
                            (flags & FNM_PERIOD) != 0, 0) == FNM_MATCH)
                return FNM_MATCH;
            p++;
        }
    }
    return r;
}


#endif /* LIBC_GLOB_FNMATCH_H */
