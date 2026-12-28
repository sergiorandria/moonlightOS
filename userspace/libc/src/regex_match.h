/*
 * regex_match.h - iterative Thompson simulation and regexec helpers.
 *
 * Verbatim split from regex.c; included only by regex.c in the libc
 * single-TU build. Not standalone: shares compiler types and patch
 * helpers defined in earlier unity headers.
 */
#ifndef LIBC_REGEX_MATCH_H
#define LIBC_REGEX_MATCH_H

/* ---- matching: iterative Thompson simulation ---- */

#define ML_MAX_THREADS 256

typedef struct {
    int pc;
    const char *sp;
} ml_thread_state_t;

static int ml_matches(ml_prog_t *p, ml_insn_t *ins, const char *s,
                      int newline) {
    (void)p;
    if (ins->op == OP_CHAR) {
        if (ins->c == -2 || ins->c == -3) return 1; /* anchor: checked
                                                      outside */
        if (*s == '\0') return 0;
        if (newline && *s == '\n') return 0;
        return (unsigned char)*s == (unsigned char)ins->c;
    }
    if (ins->op == OP_DOT) {
        if (*s == '\0') return 0;
        if (newline && *s == '\n') return 0;
        return 1;
    }
    if (ins->op == OP_CLASS) {
        unsigned char c;
        int hit;
        if (*s == '\0') return 0;
        c = (unsigned char)*s;
        hit = (ins->cls[c / 8] >> (c % 8)) & 1;
        if (ins->negate) hit = !hit;
        if (!hit) return 0;
        if (newline && c == '\n' && !ins->negate) {
            /* . classes exclude newline only via DOT; keep simple. */
        }
        return 1;
    }
    return 0;
}

static void ml_add_thread(ml_prog_t *p, ml_thread_state_t *list,
                          int *n, int pc, const char *sp, char *seen,
                          size_t prog_n, const char *base) {
    while (pc >= 0 && (size_t)pc < prog_n) {
        ml_insn_t *ins = &p->code[pc];
        if (ins->op == OP_JMP) {
            pc = ins->x;
            continue;
        }
        if (ins->op == OP_SPLIT) {
            if (!seen[pc]) {
                seen[pc] = 1;
                ml_add_thread(p, list, n, ins->y, sp, seen, prog_n,
                              base);
            }
            pc = ins->x;
            continue;
        }
        if (ins->op == OP_CHAR && (ins->c == -2 || ins->c == -3)) {
            if (ins->c == -2 && sp != base) return;
            if (ins->c == -3 && *sp != '\0') return;
            pc++;
            if (*n < ML_MAX_THREADS) {
                list[*n].pc = pc;
                list[*n].sp = sp;
                (*n)++;
            }
            return;
        }
        if (*n < ML_MAX_THREADS) {
            list[*n].pc = pc;
            list[*n].sp = sp;
            (*n)++;
        }
        return;
    }
}

static int ml_run(ml_prog_t *p, const char *s, size_t nmatch,
                  regmatch_t *pm, int eflags, int cflags, int anchored,
                  const char **win_start, const char **win_end) {
    static ml_thread_state_t cur[ML_MAX_THREADS], nxt[ML_MAX_THREADS];
    static char seen[1024];
    const char *orig = s;
    size_t prog_n = p->n;
    int newline = (cflags & REG_NEWLINE) != 0;
    (void)eflags;
    (void)nmatch;
    (void)pm;
    if (prog_n > sizeof(seen)) prog_n = sizeof(seen);
    /* Unanchored: try each start position (leftmost match). */
    for (;;) {
        int nc = 0, nn = 0, i;
        const char *pos = s;
        memset(seen, 0, prog_n);
        ml_add_thread(p, cur, &nc, 0, pos, seen, p->n, orig);
        for (;;) {
            nn = 0;
            memset(seen, 0, prog_n);
            for (i = 0; i < nc; i++) {
                ml_insn_t *ins = &p->code[cur[i].pc];
                if (ins->op == OP_MATCH) {
                    *win_start = s;
                    *win_end = pos;
                    return 0;
                }
                if (*pos == '\0') continue;
                if (!ml_matches(p, ins, pos, newline)) continue;
                ml_add_thread(p, nxt, &nn, cur[i].pc + 1, pos + 1,
                              seen, p->n, orig);
            }
            if (nn == 0) break;
            memcpy(cur, nxt, (size_t)nn * sizeof(cur[0]));
            nc = nn;
            pos++;
        }
        if (anchored || *s == '\0') break;
        s++;
    }
    (void)orig;
    return REG_NOMATCH;
}

const char *ml_match_base;

int regexec(const regex_t *re, const char *s, size_t nmatch,
            regmatch_t *pm, int flags) {
    ml_prog_t *p;
    const char *ws = 0, *we = 0;
    size_t i;
    int r, anchored = 0;
    if (!re || !re->re_prog || !s) return REG_BADPAT;
    p = re->re_prog;
    ml_match_base = s;
    if (p->n > 0 && p->code[0].op == OP_CHAR && p->code[0].c == -2)
        anchored = 1;
    r = ml_run(p, s, nmatch, pm, flags, re->re_cflags, anchored, &ws,
               &we);
    if (r != 0) return r;
    if (pm && nmatch > 0 && !(re->re_cflags & REG_NOSUB)) {
        pm[0].rm_so = (regoff_t)(ws - s);
        pm[0].rm_eo = (regoff_t)(we - s);
        for (i = 1; i < nmatch; i++) {
            pm[i].rm_so = -1;
            pm[i].rm_eo = -1;
        }
    }
    return 0;
}

void regfree(regex_t *re) {
    if (re && re->re_prog) {
        ml_prog_t *p = re->re_prog;
        free(p->code);
        free(p);
        re->re_prog = 0;
    }
}

size_t regerror(int code, const regex_t *re, char *buf, size_t n) {
    static const char *msgs[] = {"Success",
                                 "No match",
                                 "Invalid pattern",
                                 "Invalid collation",
                                 "Invalid character type",
                                 "Trailing backslash",
                                 "Invalid backreference",
                                 "Missing ]",
                                 "Missing )",
                                 "Missing }",
                                 "Invalid interval",
                                 "Invalid range",
                                 "Out of memory",
                                 "Repeat without atom"};
    const char *m = "Unknown error";
    size_t len;
    (void)re;
    if (code >= 0 && code < 14) m = msgs[code];
    len = strlen(m);
    if (n > 0) {
        size_t c = len < n - 1 ? len : n - 1;
        memcpy(buf, m, c);
        buf[c] = '\0';
    }
    return len + 1;
}

#endif /* LIBC_REGEX_MATCH_H */
