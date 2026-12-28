/*
 * utmpx_lookup.h - id matching and lookup by id or line.
 *
 * Verbatim split from utmpx.c; included only by utmpx.c in the libc
 * single-TU build. Not standalone: shares file, descriptor, slot and
 * current-record state defined in earlier unity headers.
 */
#ifndef LIBC_UTMPX_LOOKUP_H
#define LIBC_UTMPX_LOOKUP_H

static int ml_id_match(const struct utmpx *a, const struct utmpx *b) {
    if ((a->ut_type == RUN_LVL || a->ut_type == BOOT_TIME ||
         a->ut_type == NEW_TIME || a->ut_type == OLD_TIME) &&
        a->ut_type == b->ut_type)
        return 1;
    if ((a->ut_type == INIT_PROCESS || a->ut_type == LOGIN_PROCESS ||
         a->ut_type == USER_PROCESS || a->ut_type == DEAD_PROCESS) &&
        a->ut_type == b->ut_type &&
        memcmp(a->ut_id, b->ut_id, sizeof(a->ut_id)) == 0)
        return 1;
    return 0;
}

struct utmpx *getutxid(const struct utmpx *id) {
    struct utmpx *u;
    if (!id) {
        errno = EINVAL;
        return 0;
    }
    setutxent();
    while ((u = getutxent()) != 0) {
        if (ml_id_match(u, id)) return u;
    }
    return 0;
}

struct utmpx *getutxline(const struct utmpx *line) {
    struct utmpx *u;
    if (!line) {
        errno = EINVAL;
        return 0;
    }
    setutxent();
    while ((u = getutxent()) != 0) {
        if ((u->ut_type == USER_PROCESS || u->ut_type == LOGIN_PROCESS) &&
            strncmp(u->ut_line, line->ut_line, UT_LINESIZE) == 0)
            return u;
    }
    return 0;
}

#endif /* LIBC_UTMPX_LOOKUP_H */
