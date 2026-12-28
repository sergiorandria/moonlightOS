/*
 * regex_parse.h - quantifiers, concatenation, alternation and regcomp.
 *
 * Verbatim split from regex.c; included only by regex.c in the libc
 * single-TU build. Not standalone: shares compiler types and patch
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_REGEX_PARSE_H
#define LIBC_REGEX_PARSE_H

static ml_frag_t ml_apply_quant(ml_parser_t *ps, ml_frag_t f) {
    char c = *ps->pat;
    int min = 0, max = 0, greedy = 1;
    if (c == '\\' && !ps->ere) {
        if (ps->pat[1] == '{') {
            ps->pat += 2;
            c = '{';
        } else {
            return f;
        }
    } else if (c != '*' && c != '+' && c != '?' && c != '{') {
        return f;
    } else if (c != '{') {
        ps->pat++;
    }
    if (c == '*') {
        min = 0;
        max = -1;
    } else if (c == '+') {
        min = 1;
        max = -1;
    } else if (c == '?') {
        min = 0;
        max = 1;
    } else if (c == '{') {
        /* {m}, {m,}, {m,n} */
        if (!(*ps->pat >= '0' && *ps->pat <= '9')) {
            if (!ps->ere) return f; /* literal '{' in BRE */
            ps->err = REG_BADBR;
            f.start = -2;
            return f;
        }
        while (*ps->pat >= '0' && *ps->pat <= '9') {
            min = min * 10 + (*ps->pat - '0');
            ps->pat++;
            if (min > 255) {
                ps->err = REG_BADBR;
                f.start = -2;
                return f;
            }
        }
        max = min;
        if (*ps->pat == ',') {
            ps->pat++;
            if (*ps->pat == '}') {
                max = -1;
            } else {
                max = 0;
                while (*ps->pat >= '0' && *ps->pat <= '9') {
                    max = max * 10 + (*ps->pat - '0');
                    ps->pat++;
                    if (max > 255) {
                        ps->err = REG_BADBR;
                        f.start = -2;
                        return f;
                    }
                }
            }
        }
        if (!ps->ere) {
            if (ps->pat[0] != '\\' || ps->pat[1] != '}') {
                ps->err = REG_BADBR;
                f.start = -2;
                return f;
            }
            ps->pat += 2;
        } else {
            if (*ps->pat != '}') {
                ps->err = REG_BADBR;
                f.start = -2;
                return f;
            }
            ps->pat++;
        }
        if (max >= 0 && max < min) {
            ps->err = REG_BADBR;
            f.start = -2;
            return f;
        }
    }
    if (*ps->pat == '?' && ps->ere) {
        greedy = 0;
        ps->pat++;
    }
    (void)greedy;
    if (f.start < 0) {
        ps->err = REG_BADRPT;
        f.start = -2;
        return f;
    }
    /* Build: required copies by cloning the atom insns is complex;
     * instead implement bounded repetition by unrolling references:
     * since our atoms are single insns plus patch lists, duplicate
     * the fragment (f.start .. patch) min times, then optional tail. */
    if (min == 0 && max == 1) {
        /* Optional: split -> f, skip. */
        ml_insn_t s;
        int sl;
        memset(&s, 0, sizeof(s));
        s.op = OP_SPLIT;
        s.x = f.start;
        s.y = -1;
        sl = ml_emit(ps->prog, s);
        if (sl < 0) {
            ps->err = REG_ESPACE;
            f.start = -2;
            return f;
        }
        {
            ml_patch_t o = ml_single(ps->prog, sl);
            o = ml_merge(ps->prog, f.out, o);
            return ml_frag(sl, o);
        }
    }
    if (min <= 1 && max < 0) {
        /* Star/plus via split loop. */
        ml_insn_t s;
        int sl;
        memset(&s, 0, sizeof(s));
        s.op = OP_SPLIT;
        s.x = f.start;
        s.y = -1;
        sl = ml_emit(ps->prog, s);
        if (sl < 0) {
            ps->err = REG_ESPACE;
            f.start = -2;
            return f;
        }
        ml_patch(ps->prog, &f.out, sl);
        if (min == 0) {
            ml_patch_t o = ml_single(ps->prog, sl);
            return ml_frag(sl, o);
        }
        return ml_frag(f.start, ml_single(ps->prog, sl));
    }
    /* General {m,n}: unroll by re-emitting copies of the atom range.
     * The atom is a single insn only when start==the atom; compound
     * atoms (groups) span [start..patch). Re-emit that span. */
    {
        int lo = f.start, hi = (int)ps->prog->n;
        int k, need = min > 0 ? min - 1 : 0;
        int opt = max < 0 ? 4 : max - min; /* cap unbounded at 4 */
        ml_patch_t tail = f.out;
        if (opt > 8) opt = 8;
        for (k = 0; k < need + opt; k++) {
            int j, base = (int)ps->prog->n, cur = -1;
            ml_patch_t rests = {0, 0, 0};
            for (j = lo; j < hi; j++) {
                ml_insn_t cp = ps->prog->code[j];
                if (cp.x >= 0) cp.x += base - lo;
                if (cp.op == OP_SPLIT && cp.y >= 0) cp.y += base - lo;
                cur = ml_emit(ps->prog, cp);
                if (cur < 0) {
                    ps->err = REG_ESPACE;
                    f.start = -2;
                    return f;
                }
            }
            /* Stitch: previous tail jumps to this copy. */
            ml_patch(ps->prog, &tail, base);
            /* Collect this copy's dangling outs. */
            for (j = base; j < (int)ps->prog->n; j++) {
                if ((ps->prog->code[j].op != OP_SPLIT &&
                     ps->prog->code[j].x < 0) ||
                    (ps->prog->code[j].op == OP_SPLIT &&
                     (ps->prog->code[j].x < 0 ||
                      ps->prog->code[j].y < 0)))
                    ml_patch_add(ps->prog, &rests, j);
            }
            if (k < need) {
                tail = rests;
            } else {
                /* Optional copy: split around it. */
                ml_insn_t s;
                int sl;
                memset(&s, 0, sizeof(s));
                s.op = OP_SPLIT;
                s.x = base;
                s.y = -1;
                sl = ml_emit(ps->prog, s);
                if (sl < 0) {
                    ps->err = REG_ESPACE;
                    f.start = -2;
                    return f;
                }
                ml_patch(ps->prog, &tail, sl);
                tail = ml_merge(ps->prog, rests,
                                ml_single(ps->prog, sl));
            }
        }
        return ml_frag(f.start, tail);
    }
}

static ml_frag_t ml_parse_concat(ml_parser_t *ps) {
    ml_frag_t head = {-1, {0, 0, 0}};
    int first = 1;
    for (;;) {
        char c = *ps->pat;
        ml_frag_t a;
        if (c == '\0' || c == ')' || c == '|') break;
        if (!ps->ere && c == '\\' &&
            (ps->pat[1] == ')' || ps->pat[1] == '|'))
            break;
        a = ml_parse_atom(ps);
        if (a.start == -2) return a;
        if (a.start < 0) {
            ps->err = REG_BADPAT;
            return a;
        }
        a = ml_apply_quant(ps, a);
        if (a.start == -2) return a;
        if (first) {
            head = a;
            first = 0;
        } else {
            ml_patch(ps->prog, &head.out, a.start);
            head.out = a.out;
        }
    }
    if (first) {
        /* Empty: matches empty string. */
        ml_insn_t j;
        int l;
        memset(&j, 0, sizeof(j));
        j.op = OP_JMP;
        j.x = -1;
        l = ml_emit(ps->prog, j);
        if (l < 0) {
            ps->err = REG_ESPACE;
            head.start = -2;
            return head;
        }
        head.start = l;
        head.out = ml_single(ps->prog, l);
    }
    return head;
}

static ml_frag_t ml_parse_alt(ml_parser_t *ps) {
    ml_frag_t left = ml_parse_concat(ps);
    char c;
    if (left.start == -2) return left;
    for (;;) {
        ml_insn_t s;
        int sl;
        ml_frag_t right;
        if (ps->ere) {
            if (*ps->pat != '|') break;
            ps->pat++;
        } else {
            if (ps->pat[0] != '\\' || ps->pat[1] != '|') break;
            ps->pat += 2;
        }
        right = ml_parse_concat(ps);
        if (right.start == -2) return right;
        memset(&s, 0, sizeof(s));
        s.op = OP_SPLIT;
        s.x = left.start;
        s.y = right.start;
        sl = ml_emit(ps->prog, s);
        if (sl < 0) {
            ps->err = REG_ESPACE;
            left.start = -2;
            return left;
        }
        left.out = ml_merge(ps->prog, left.out, right.out);
        left.start = sl;
        c = 0;
        (void)c;
    }
    return left;
}

int regcomp(regex_t *re, const char *pat, int flags) {
    ml_prog_t *p;
    ml_parser_t ps;
    ml_frag_t f;
    ml_insn_t m;
    int ml;
    if (!re || !pat) return REG_BADPAT;
    if (flags & ~(REG_EXTENDED | REG_ICASE | REG_NOSUB | REG_NEWLINE))
        return REG_BADPAT;
    p = calloc(1, sizeof(*p));
    if (!p) return REG_ESPACE;
    ps.pat = pat;
    ps.ere = (flags & REG_EXTENDED) != 0;
    ps.icase = (flags & REG_ICASE) != 0;
    ps.prog = p;
    ps.err = 0;
    ps.groups = 0;
    ps.depth = 0;
    if (*pat == '*' || *pat == '+' || *pat == '?' || *pat == '{') {
        free(p);
        return REG_BADRPT;
    }
    f = ml_parse_alt(&ps);
    if (f.start == -2 || (*ps.pat != '\0')) {
        int e = ps.err ? ps.err : REG_BADPAT;
        free(p->code);
        free(p);
        return e;
    }
    memset(&m, 0, sizeof(m));
    m.op = OP_MATCH;
    ml = ml_emit(p, m);
    if (ml < 0) {
        free(p->code);
        free(p);
        return REG_ESPACE;
    }
    ml_patch(p, &f.out, ml);
    re->re_prog = p;
    re->re_nsub = (size_t)ps.groups;
    re->re_cflags = flags;
    return 0;
}


#endif /* LIBC_REGEX_PARSE_H */
