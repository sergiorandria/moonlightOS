/*
 * glob_extglob.h - ksh extglob group matching.
 *
 * Verbatim split from glob.c; included only by glob.c in the libc
 * single-TU build. Not standalone: shares match helpers defined in
 * earlier unity headers.
 */
#ifndef LIBC_GLOB_EXTGLOB_H
#define LIBC_GLOB_EXTGLOB_H

/* ---- ksh extglob: ?() *() +() @() !() (FNM_EXTMATCH) ---- */

/* Find the ')' matching the '(' at *open (nesting + escapes +
 * bracket classes honored). Returns pointer to it, or 0. */
static const char *ml_ext_close(const char *open) {
    int depth = 0;
    const char *p = open;
    if (*p != '(') return 0;
    while (*p) {
        if (*p == '\\' && p[1]) {
            p += 2;
            continue;
        }
        if (*p == '[') {
            p++;
            if (*p == ']') p++;
            while (*p && *p != ']') {
                if (*p == '\\' && p[1]) p++;
                p++;
            }
            if (*p) p++;
            continue;
        }
        if (*p == '(') depth++;
        else if (*p == ')') {
            depth--;
            if (depth == 0) return p;
        }
        p++;
    }
    return 0;
}

/* Try matching: alternative ALT (NUL-terminated copy) then REST
 * against S, with pathname/period/flags. */
static int ml_ext_try(const char *alt, const char *rest, const char *s,
                      int flags, int pathname, int period, int nest);

/* Split the group body at top-level '|' and try each alternative. */
static int ml_ext_alts(const char *body, const char *close,
                       const char *rest, const char *s, int flags,
                       int pathname, int period, char op, int nest) {
    const char *start = body;
    const char *p = body;
    int depth = 0;
    (void)op;
    for (;;) {
        int is_end = (p == close);
        if (!is_end) {
            if (*p == '\\' && p[1]) {
                p += 2;
                continue;
            }
            if (*p == '[') {
                const char *q = p + 1;
                if (*q == ']') q++;
                while (*q && *q != ']') {
                    if (*q == '\\' && q[1]) q++;
                    q++;
                }
                p = *q ? q + 1 : q;
                continue;
            }
            if (*p == '(') {
                /* Nested extglob opener only if prefixed by an op
                 * letter; a bare '(' is literal. */
                if (p > body &&
                    (p[-1] == '?' || p[-1] == '*' || p[-1] == '+' ||
                     p[-1] == '@' || p[-1] == '!'))
                    depth++;
                p++;
                continue;
            }
            if (*p == ')') {
                if (depth > 0) depth--;
                p++;
                continue;
            }
            if (*p == '|' && depth == 0) {
                char alt[256];
                size_t n = (size_t)(p - start);
                if (n >= sizeof(alt)) return FNM_NOMATCH;
                memcpy(alt, start, n);
                alt[n] = '\0';
                if (ml_ext_try(alt, rest, s, flags, pathname, period, nest + 1) ==
                    FNM_MATCH)
                    return FNM_MATCH;
                start = p + 1;
                p++;
                continue;
            }
            p++;
            continue;
        }
        {
            char alt[256];
            size_t n = (size_t)(p - start);
            if (n >= sizeof(alt)) return FNM_NOMATCH;
            memcpy(alt, start, n);
            alt[n] = '\0';
            return ml_ext_try(alt, rest, s, flags, pathname, period, nest + 1);
        }
    }
}

static int ml_ext_try(const char *alt, const char *rest, const char *s,
                      int flags, int pathname, int period, int nest) {
    /* Match ALT then REST by splitting s at every position. Bounded
     * (256) and correct: ALT is a plain sub-pattern here. */
    char combo[512];
    if (strlen(alt) + strlen(rest) + 1 >= sizeof(combo))
        return FNM_NOMATCH;
    strcpy(combo, alt);
    strcat(combo, rest);
    return ml_fn_match(combo, s, flags & ~FNM_EXTMATCH, pathname, period, nest);
}

/* Match an extglob group starting at PAT (op letter + '(' ... ')'),
 * then continue with the pattern after ')'. Returns FNM_MATCH /
 * FNM_NOMATCH, or -1 if PAT is not an extglob. */
static int ml_ext_group(const char *pat, const char *s, int flags,
                        int pathname, int period, int nest) {
    char op = pat[0];
    const char *close, *rest;
    char body[256];
    size_t n;
    if (op != '?' && op != '*' && op != '+' && op != '@' && op != '!')
        return -1;
    if (pat[1] != '(') return -1;
    close = ml_ext_close(pat + 1);
    if (!close) return -1;
    rest = close + 1;
    n = (size_t)(close - (pat + 2));
    if (n >= sizeof(body)) return FNM_NOMATCH;
    memcpy(body, pat + 2, n);
    body[n] = '\0';
    if (op == '@') {
        return ml_ext_alts(body, body + n, rest, s, flags, pathname,
                           period, op, nest);
    }
    if (op == '!') {
        /* Match iff some split point defeats every alternative. */
        size_t slen = strlen(s), cut;
        char tail[256], head[256];
        if (slen >= sizeof(head)) return FNM_NOMATCH;
        for (cut = 0; cut <= slen; cut++) {
            const char *start = body;
            const char *p = body;
            int depth = 0, any_hit = 0;
            memcpy(head, s, cut);
            head[cut] = '\0';
            /* Check each alternative against head[0,cut). */
            for (;;) {
                int is_end = (*p == '\0');
                if (!is_end) {
                    if (*p == '\\' && p[1]) {
                        p += 2;
                        continue;
                    }
                    if (*p == '(' && p > body &&
                        (p[-1] == '?' || p[-1] == '*' || p[-1] == '+' ||
                         p[-1] == '@' || p[-1] == '!'))
                        depth++;
                    else if (*p == ')' && depth > 0)
                        depth--;
                    else if (*p == '|' && depth == 0) {
                        char alt[256];
                        size_t m = (size_t)(p - start);
                        if (m < sizeof(alt)) {
                            memcpy(alt, start, m);
                            alt[m] = '\0';
                            if (ml_fn_match(alt, head,
                                            flags & ~FNM_EXTMATCH,
                                            pathname, 0, nest + 1) == FNM_MATCH)
                                any_hit = 1;
                        }
                        start = p + 1;
                    }
                    p++;
                    continue;
                }
                {
                    char alt[256];
                    size_t m = (size_t)(p - start);
                    if (m < sizeof(alt)) {
                        memcpy(alt, start, m);
                        alt[m] = '\0';
                        if (ml_fn_match(alt, head,
                                        flags & ~FNM_EXTMATCH, pathname,
                                        0, nest + 1) == FNM_MATCH)
                            any_hit = 1;
                    }
                    break;
                }
            }
            if (!any_hit) {
                size_t rl = strlen(rest), tl = strlen(s + cut);
                if (rl + tl + 1 >= sizeof(tail)) continue;
                strcpy(tail, s + cut);
                if (ml_fn_match(rest, tail, flags & ~FNM_EXTMATCH,
                                pathname, 0, nest + 1) == FNM_MATCH)
                    return FNM_MATCH;
            }
        }
        return FNM_NOMATCH;
    }
    /* ? * + : bounded repetition over greedy spans. ?() = 0..1,
     * *() = 0.., +() = 1...  Try longest-first (512 cap). */
    {
        size_t slen = strlen(s), cut, lo = (op == '+') ? 1 : 0;
        char head[512], tail[512];
        if (slen >= sizeof(head)) return FNM_NOMATCH;
        for (cut = slen; cut >= lo; cut--) {
            int ok = 1;
            if (cut == 0 && op == '?') {
                /* Zero reps: alternatives match empty? Only empty
                 * alternatives can; approximate via empty-alt. */
            }
            memcpy(head, s, cut);
            head[cut] = '\0';
            /* Verify head is 1+ (or 0+) repetitions of alternatives. */
            if (cut > 0 || op != '?') {
                size_t pos = 0;
                int reps = 0;
                while (pos < cut) {
                    /* One repetition = one alternative matching a
                     * non-empty prefix of head[pos:]. */
                    size_t best = 0;
                    const char *st2 = body;
                    const char *q = body;
                    int d2 = 0;
                    for (;;) {
                        int is_end = (*q == '\0');
                        if (!is_end) {
                            if (*q == '\\' && q[1]) {
                                q += 2;
                                continue;
                            }
                            if (*q == '(' && q > body &&
                                (q[-1] == '?' || q[-1] == '*' ||
                                 q[-1] == '+' || q[-1] == '@' ||
                                 q[-1] == '!'))
                                d2++;
                            else if (*q == ')' && d2 > 0)
                                d2--;
                            else if (*q == '|' && d2 == 0) {
                                char alt[256];
                                size_t m = (size_t)(q - st2), L;
                                if (m < sizeof(alt)) {
                                    memcpy(alt, st2, m);
                                    alt[m] = '\0';
                                    for (L = cut - pos; L > 0; L--) {
                                        char tmp[512];
                                        memcpy(tmp, head + pos, L);
                                        tmp[L] = '\0';
                                        if (ml_fn_match(
                                                alt, tmp,
                                                flags & ~FNM_EXTMATCH,
                                                pathname, 0, nest + 1) ==
                                            FNM_MATCH) {
                                            if (L > best) best = L;
                                            break;
                                        }
                                    }
                                }
                                st2 = q + 1;
                            }
                            q++;
                            continue;
                        }
                        {
                            char alt[256];
                            size_t m = (size_t)(q - st2), L;
                            if (m < sizeof(alt)) {
                                memcpy(alt, st2, m);
                                alt[m] = '\0';
                                for (L = cut - pos; L > 0; L--) {
                                    char tmp[512];
                                    memcpy(tmp, head + pos, L);
                                    tmp[L] = '\0';
                                    if (ml_fn_match(
                                            alt, tmp,
                                            flags & ~FNM_EXTMATCH,
                                            pathname, 0, nest + 1) == FNM_MATCH) {
                                        if (L > best) best = L;
                                        break;
                                    }
                                }
                            }
                            break;
                        }
                    }
                    if (best == 0) {
                        ok = 0;
                        break;
                    }
                    pos += best;
                    reps++;
                }
                if (!ok || (op == '+' && reps < 1)) continue;
                if (op == '?' && reps > 1) continue;
            }
            {
                size_t rl = strlen(rest), tl = strlen(s + cut);
                if (rl + tl + 1 >= sizeof(tail)) continue;
                strcpy(tail, s + cut);
                if (ml_fn_match(rest, tail, flags & ~FNM_EXTMATCH,
                                pathname, 0, nest + 1) == FNM_MATCH)
                    return FNM_MATCH;
            }
            if (cut == 0) break;
        }
        return FNM_NOMATCH;
    }
}


#endif /* LIBC_GLOB_EXTGLOB_H */
