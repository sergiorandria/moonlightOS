/*
 * shadow_reentrant.h - reentrant by-name and enumeration lookups.
 *
 * Verbatim split from shadow.c; included only by shadow.c in the
 * libc single-TU build. Not standalone: shares fallback rows,
 * parser and enumeration state defined in earlier unity headers.
 */
#ifndef LIBC_SHADOW_REENTRANT_H
#define LIBC_SHADOW_REENTRANT_H

int getspnam_r(const char *name, struct spwd *sp, char *buf, size_t n,
               struct spwd **result) {
    FILE *fp;
    char line[512];
    *result = 0;
    if (!name || !sp || !buf || n == 0) {
        errno = EINVAL;
        return EINVAL;
    }
    fp = fopen("/etc/shadow", "r");
    if (fp) {
        while (fgets(line, sizeof(line), fp)) {
            char *nl;
            if (line[0] == '#') continue;
            nl = strchr(line, '\n');
            if (nl) *nl = '\0';
            if (ml_parse_sp(line, sp, buf, n) != 0) continue;
            if (strcmp(sp->sp_namp, name) == 0) {
                fclose(fp);
                *result = sp;
                return 0;
            }
        }
        fclose(fp);
    }
    {
        int i;
        for (i = 0; ml_sh_fallback[i].sp_namp; i++) {
            if (strcmp(ml_sh_fallback[i].sp_namp, name) == 0) {
                char tmp[256];
                snprintf(tmp, sizeof(tmp), "%s:%s:0:-1:-1:-1:-1:-1:-1",
                         ml_sh_fallback[i].sp_namp,
                         ml_sh_fallback[i].sp_pwdp);
                if (ml_parse_sp(tmp, sp, buf, n) != 0) return ERANGE;
                *result = sp;
                return 0;
            }
        }
    }
    return ENOENT;
}

int getspent_r(struct spwd *sp, char *buf, size_t n, struct spwd **result) {
    struct spwd *cur;
    *result = 0;
    if (!sp || !buf || n == 0) {
        errno = EINVAL;
        return EINVAL;
    }
    cur = getspent();
    if (!cur) return ENOENT;
    {
        char tmp[256];
        snprintf(tmp, sizeof(tmp), "%s:%s:%ld:%ld:%ld:%ld:%ld:%ld:%lu",
                 cur->sp_namp, cur->sp_pwdp, cur->sp_lstchg, cur->sp_min,
                 cur->sp_max, cur->sp_warn, cur->sp_inact, cur->sp_expire,
                 cur->sp_flag);
        if (ml_parse_sp(tmp, sp, buf, n) != 0) return ERANGE;
    }
    *result = sp;
    return 0;
}

#endif /* LIBC_SHADOW_REENTRANT_H */
