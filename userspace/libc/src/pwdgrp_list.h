/*
 * pwdgrp_list.h - group membership list construction.
 *
 * Verbatim split from pwdgrp.c; included only by pwdgrp.c in the
 * libc single-TU build. Not standalone: shares user/group tables
 * and helpers defined in earlier unity headers.
 */
#ifndef LIBC_PWDGRP_LIST_H
#define LIBC_PWDGRP_LIST_H

int getgrouplist(const char *user, gid_t group, gid_t *groups,
                 int *ngroups) {
    struct group *g;
    int n = 0, need = 1, i, total = 0;
    if (!user || !groups || !ngroups) {
        errno = EINVAL;
        return -1;
    }
    /* Count first (primary + memberships). */
    setgrent();
    while ((g = getgrent()) != 0) {
        int member = (g->gr_gid == group);
        if (!member) {
            char **m;
            for (m = g->gr_mem; m && *m; m++) {
                if (strcmp(*m, user) == 0) {
                    member = 1;
                    break;
                }
            }
        }
        if (member) total++;
    }
    endgrent();
    if (*ngroups < total) {
        /* Still report the count the caller needs. */
        *ngroups = total;
        errno = ERANGE;
        return -1;
    }
    (void)need;
    setgrent();
    while ((g = getgrent()) != 0) {
        int member = (g->gr_gid == group), dup = 0;
        if (!member) {
            char **m;
            for (m = g->gr_mem; m && *m; m++) {
                if (strcmp(*m, user) == 0) {
                    member = 1;
                    break;
                }
            }
        }
        if (!member) continue;
        for (i = 0; i < n; i++)
            if (groups[i] == g->gr_gid) {
                dup = 1;
                break;
            }
        if (!dup) groups[n++] = g->gr_gid;
    }
    endgrent();
    /* Primary group first (conventional order). */
    for (i = 0; i < n; i++) {
        if (groups[i] == group) {
            gid_t t = groups[0];
            groups[0] = groups[i];
            groups[i] = t;
            break;
        }
    }
    if (n == 0) {
        groups[0] = group;
        n = 1;
    }
    *ngroups = n;
    return n;
}

#endif /* LIBC_PWDGRP_LIST_H */
