/*
 * regex_compile.h - NFA program types, emit helpers and atom parser.
 *
 * Verbatim split from regex.c; included only by regex.c in the libc
 * single-TU build. Not standalone: shares compiler types and patch
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_REGEX_COMPILE_H
#define LIBC_REGEX_COMPILE_H

typedef enum {
    OP_CHAR,
    OP_DOT,
    OP_CLASS,
    OP_SPLIT,
    OP_JMP,
    OP_MATCH
} ml_op_t;

typedef struct {
    ml_op_t op;
    int c;
    int x, y;
    unsigned char cls[32];
    int negate;
} ml_insn_t;

typedef struct {
    ml_insn_t *code;
    size_t n, cap;
    int nsub;
} ml_prog_t;

static int ml_emit(ml_prog_t *p, ml_insn_t ins) {
    if (p->n == p->cap) {
        size_t nc = p->cap ? p->cap * 2 : 32;
        ml_insn_t *c = realloc(p->code, nc * sizeof(*c));
        if (!c) return -1;
        p->code = c;
        p->cap = nc;
    }
    p->code[p->n] = ins;
    return (int)p->n++;
}

/* Patch list for dangling arrows (standard Thompson construction). */
typedef struct {
    int *locs;
    size_t n, cap;
} ml_patch_t;

static int ml_patch_add(ml_prog_t *p, ml_patch_t *l, int loc) {
    (void)p;
    if (l->n == l->cap) {
        size_t nc = l->cap ? l->cap * 2 : 16;
        int *v = realloc(l->locs, nc * sizeof(*v));
        if (!v) return -1;
        l->locs = v;
        l->cap = nc;
    }
    l->locs[l->n++] = loc;
    return 0;
}

typedef struct {
    int start;
    ml_patch_t out;
} ml_frag_t;

typedef struct {
    const char *pat;
    int ere;
    int icase;
    ml_prog_t *prog;
    int err;
    int groups;
    int depth; /* group nesting: bounded so a hostile pattern cannot
                  * exhaust a small service stack via parse recursion */
} ml_parser_t;
#define ML_PARSE_DEPTH_MAX 32

static ml_frag_t ml_frag(int start, ml_patch_t out) {
    ml_frag_t f;
    f.start = start;
    f.out = out;
    return f;
}

static void ml_patch(ml_prog_t *p, ml_patch_t *l, int target) {
    size_t i;
    for (i = 0; i < l->n; i++) {
        int loc = l->locs[i];
        if (p->code[loc].op == OP_SPLIT) {
            if (p->code[loc].x < 0) p->code[loc].x = target;
            else if (p->code[loc].y < 0) p->code[loc].y = target;
        } else {
            p->code[loc].x = target;
        }
    }
    free(l->locs);
    l->locs = 0;
    l->n = l->cap = 0;
}

static ml_patch_t ml_single(ml_prog_t *p, int loc) {
    ml_patch_t l = {0, 0, 0};
    ml_patch_add(p, &l, loc);
    return l;
}

static ml_patch_t ml_merge(ml_prog_t *p, ml_patch_t a, ml_patch_t b) {
    size_t i;
    for (i = 0; i < b.n; i++) ml_patch_add(p, &a, b.locs[i]);
    free(b.locs);
    return a;
}

static int ml_lower(int c) {
    return (c >= 'A' && c <= 'Z') ? c + 32 : c;
}

static ml_frag_t ml_parse_alt(ml_parser_t *ps);

static int ml_parse_class(ml_parser_t *ps, ml_insn_t *out) {
    int negate = 0;
    memset(out, 0, sizeof(*out));
    out->op = OP_CLASS;
    if (*ps->pat == '^') {
        negate = 1;
        ps->pat++;
    }
    if (*ps->pat == ']') {
        out->cls[']' / 8] |= (unsigned char)(1u << (']' % 8));
        ps->pat++;
    }
    while (*ps->pat && *ps->pat != ']') {
        int lo, hi;
        if (*ps->pat == '\\' && ps->pat[1]) ps->pat++;
        lo = (unsigned char)*ps->pat++;
        if (*ps->pat == '-' && ps->pat[1] && ps->pat[1] != ']') {
            ps->pat++;
            if (*ps->pat == '\\' && ps->pat[1]) ps->pat++;
            hi = (unsigned char)*ps->pat++;
            if (hi < lo) {
                ps->err = REG_ERANGE;
                return -1;
            }
        } else {
            hi = lo;
        }
        for (; lo <= hi; lo++) {
            int c = lo;
            out->cls[c / 8] |= (unsigned char)(1u << (c % 8));
            if (ps->icase) {
                int o = c >= 'a' && c <= 'z' ? c - 32
                       : c >= 'A' && c <= 'Z' ? c + 32
                                              : -1;
                if (o >= 0)
                    out->cls[o / 8] |= (unsigned char)(1u << (o % 8));
            }
        }
    }
    if (*ps->pat != ']') {
        ps->err = REG_EBRACK;
        return -1;
    }
    ps->pat++;
    out->negate = negate;
    return 0;
}

static ml_frag_t ml_parse_atom(ml_parser_t *ps) {
    ml_frag_t f = {-1, {0, 0, 0}};
    ml_insn_t ins;
    int loc;
    char c = *ps->pat;
    if (c == '\0' || c == ')' || (c == '|' && ps->ere)) return f;
    if (c == '^' || c == '$') {
        /* Anchors are assertions here: emit a zero-width op as a
         * class matching nothing... handled at match time instead:
         * mark via special CHAR with c<0. */
        memset(&ins, 0, sizeof(ins));
        ins.op = OP_CHAR;
        ins.c = c == '^' ? -2 : -3;
        ins.x = -1;
        ps->pat++;
        loc = ml_emit(ps->prog, ins);
        if (loc < 0) {
            ps->err = REG_ESPACE;
            return f;
        }
        return ml_frag(loc, ml_single(ps->prog, loc));
    }
    if (c == '.') {
        memset(&ins, 0, sizeof(ins));
        ins.op = OP_DOT;
        ins.x = -1;
        ps->pat++;
    } else if (c == '[') {
        ps->pat++;
        if (ml_parse_class(ps, &ins) != 0) return f;
        ins.x = -1;
    } else if (c == '(') {
        if (!ps->ere && ps->pat[1] != '\\') {
            /* BRE literal paren. */
            goto literal;
        }
        if (!ps->ere) ps->pat++; /* skip backslash of \( */
        ps->pat++;
        ps->groups++;
        if (ps->depth >= ML_PARSE_DEPTH_MAX) {
            ps->err = REG_BADPAT;
            return f;
        }
        ps->depth++;
        {
            ml_frag_t sub = ml_parse_alt(ps);
            ps->depth--;
            if (*ps->pat != ')') {
                ps->err = REG_EPAREN;
                return f;
            }
            ps->pat++;
            if (!ps->ere) {
                if (*ps->pat == '\\') ps->pat++;
            }
            return sub;
        }
    } else if (c == '\\') {
        char n = ps->pat[1];
        if (n == '\0') {
            ps->err = REG_EESCAPE;
            return f;
        }
        if (!ps->ere && (n == '(' || n == ')' || n == '|' || n == '{')) {
            /* BRE opener: handle ( and | specially below. */
            if (n == '(') {
                ps->pat += 2;
                ps->groups++;
                if (ps->depth >= ML_PARSE_DEPTH_MAX) {
                    ps->err = REG_BADPAT;
                    return f;
                }
                ps->depth++;
                {
                    ml_frag_t sub = ml_parse_alt(ps);
                    ps->depth--;
                    if (ps->pat[0] != '\\' || ps->pat[1] != ')') {
                        ps->err = REG_EPAREN;
                        return f;
                    }
                    ps->pat += 2;
                    return sub;
                }
            }
            if (n == '|') {
                ps->pat += 2;
                /* Alternation inside BRE group: parse rest as alt. */
                if (ps->depth >= ML_PARSE_DEPTH_MAX) {
                    ps->err = REG_BADPAT;
                    return f;
                }
                ps->depth++;
                {
                    ml_frag_t sub = ml_parse_alt(ps);
                    ps->depth--;
                    return sub;
                }
            }
            if (n == '{') {
                /* Interval handled by quantifier stage; treat as
                 * literal '{' here (caller re-examines). */
                goto literal;
            }
        }
        ps->pat += 2;
        memset(&ins, 0, sizeof(ins));
        ins.op = OP_CHAR;
        if (n == 'n') n = '\n';
        else if (n == 't') n = '\t';
        else if (n == 'r') n = '\r';
        else if (n == 'f') n = '\f';
        ins.c = ps->icase ? ml_lower((unsigned char)n)
                          : (unsigned char)n;
        ins.x = -1;
        if (ps->icase) {
            /* Case-insensitive char: widen to a class of both cases. */
            int ch = (unsigned char)n;
            if ((ch >= 'a' && ch <= 'z') ||
                (ch >= 'A' && ch <= 'Z')) {
                memset(&ins, 0, sizeof(ins));
                ins.op = OP_CLASS;
                ins.cls[ch / 8] |= (unsigned char)(1u << (ch % 8));
                ins.cls[ml_lower(ch) / 8] |=
                    (unsigned char)(1u << (ml_lower(ch) % 8));
                {
                    int up =
                        ch >= 'a' ? ch - 32 : ch >= 'A' ? ch + 32 : ch;
                    ins.cls[up / 8] |=
                        (unsigned char)(1u << (up % 8));
                }
                ins.x = -1;
            }
        }
    } else if (c == '*' || c == '+' || c == '?' || c == '{' ||
               c == '|' || c == ')') {
        if (!ps->ere && c != '*') goto literal;
        ps->err = REG_BADRPT;
        return f;
    } else {
    literal:
        memset(&ins, 0, sizeof(ins));
        ins.op = OP_CHAR;
        ins.c = ps->icase ? ml_lower((unsigned char)c)
                          : (unsigned char)c;
        ins.x = -1;
        if (ps->icase) {
            int ch = (unsigned char)c;
            if ((ch >= 'a' && ch <= 'z') ||
                (ch >= 'A' && ch <= 'Z')) {
                memset(&ins, 0, sizeof(ins));
                ins.op = OP_CLASS;
                ins.cls[ch / 8] |= (unsigned char)(1u << (ch % 8));
                {
                    int o = ch >= 'a' ? ch - 32 : ch + 32;
                    ins.cls[o / 8] |= (unsigned char)(1u << (o % 8));
                }
                ins.x = -1;
            }
        }
        ps->pat++;
    }
    loc = ml_emit(ps->prog, ins);
    if (loc < 0) {
        ps->err = REG_ESPACE;
        return f;
    }
    return ml_frag(loc, ml_single(ps->prog, loc));
}


#endif /* LIBC_REGEX_COMPILE_H */
