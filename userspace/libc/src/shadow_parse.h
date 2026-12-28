/*
 * shadow_parse.h - static fallback rows, line parser and stream entry parsing.
 *
 * Verbatim split from shadow.c; included only by shadow.c in the
 * libc single-TU build. Not standalone: shares fallback rows,
 * parser and enumeration state defined in earlier unity headers.
 */
#ifndef LIBC_SHADOW_PARSE_H
#define LIBC_SHADOW_PARSE_H

static struct spwd ml_sh_fallback[] = {
    {"root", "x", 0, 0, 99999, 7, 0, 0, 0},
    {"nobody", "x", 0, 0, 99999, 7, 0, 0, 0},
    {0, 0, 0, 0, 0, 0, 0, 0, 0},
};

/* Parse one "name:pass:lstchg:min:max:warn:inactive:expire:flag" line.
 * Numeric fields default to -1 (unset) except lstchg (0). */
static int ml_parse_sp(const char *line, struct spwd *sp, char *buf,
                       size_t n) {
    char *fields[9];
    int i = 0;
    size_t need;
    char *p = buf;
    if (!line || !sp || !buf || n == 0) return -1;
    need = strlen(line) + 1;
    if (need > n) {
        errno = ERANGE;
        return -1;
    }
    memcpy(buf, line, need);
    /* Split into up to 9 fields. */
    fields[0] = buf;
    for (i = 1; i < 9; i++) fields[i] = 0;
    i = 0;
    for (p = buf; *p && i < 9; p++) {
        if (*p == ':') {
            *p = '\0';
            if (++i < 9) fields[i] = (char *)p + 1;
        }
    }
    if (!fields[0][0]) return -1;
    sp->sp_namp = fields[0];
    sp->sp_pwdp = fields[1] ? fields[1] : (char *)"";
    sp->sp_lstchg = fields[2] && fields[2][0] ? atol(fields[2]) : 0;
    sp->sp_min = fields[3] && fields[3][0] ? atol(fields[3]) : -1;
    sp->sp_max = fields[4] && fields[4][0] ? atol(fields[4]) : -1;
    sp->sp_warn = fields[5] && fields[5][0] ? atol(fields[5]) : -1;
    sp->sp_inact = fields[6] && fields[6][0] ? atol(fields[6]) : -1;
    sp->sp_expire = fields[7] && fields[7][0] ? atol(fields[7]) : -1;
    sp->sp_flag = fields[8] && fields[8][0] ? (unsigned long)atol(fields[8])
                                            : (unsigned long)-1;
    return 0;
}

int sgetspent(const char *s, struct spwd *sp, char *buf, size_t n) {
    return ml_parse_sp(s, sp, buf, n);
}

int fgetspent(FILE *fp, struct spwd *sp, char *buf, size_t n) {
    char line[512];
    if (!fp) {
        errno = EINVAL;
        return -1;
    }
    for (;;) {
        if (!fgets(line, sizeof(line), fp)) return -1;
        if (line[0] == '#' || line[0] == '\n') continue;
        line[strcspn(line, "\n")] = '\0';
        if (ml_parse_sp(line, sp, buf, n) == 0) return 0;
        /* Malformed line: skip, keep scanning. */
    }
}

#endif /* LIBC_SHADOW_PARSE_H */
