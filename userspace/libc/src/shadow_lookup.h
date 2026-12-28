/*
 * shadow_lookup.h - by-name lookup over file and fallback rows.
 *
 * Verbatim split from shadow.c; included only by shadow.c in the
 * libc single-TU build. Not standalone: shares fallback rows,
 * parser and enumeration state defined in earlier unity headers.
 */
#ifndef LIBC_SHADOW_LOOKUP_H
#define LIBC_SHADOW_LOOKUP_H

struct spwd *getspnam(const char *name) {
    struct spwd *sp;
    int i;
    if (!name) {
        errno = EINVAL;
        return 0;
    }
    setspent();
    while ((sp = getspent()) != 0) {
        if (strcmp(sp->sp_namp, name) == 0) {
            endspent();
            return sp;
        }
    }
    endspent();
    /* Static fallback (covers missing /etc/shadow). */
    for (i = 0; ml_sh_fallback[i].sp_namp; i++)
        if (strcmp(ml_sh_fallback[i].sp_namp, name) == 0)
            return &ml_sh_fallback[i];
    errno = ENOENT;
    return 0;
}

#endif /* LIBC_SHADOW_LOOKUP_H */
