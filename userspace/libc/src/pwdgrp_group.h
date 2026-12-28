/*
 * pwdgrp_group.h - group lookup and reentrant copies.
 *
 * Verbatim split from pwdgrp.c; included only by pwdgrp.c in the
 * libc single-TU build. Not standalone: shares user/group tables
 * and helpers defined in earlier unity headers.
 */
#ifndef LIBC_PWDGRP_GROUP_H
#define LIBC_PWDGRP_GROUP_H

struct group *getgrnam(const char *name) {
    int i;
    if (!name) return 0;
    for (i = 0; i < 2; i++)
        if (strcmp(name, ml_groups[i].gr_name) == 0)
            return &ml_groups[i];
    return 0;
}

struct group *getgrgid(gid_t gid) {
    int i;
    for (i = 0; i < 2; i++)
        if (ml_groups[i].gr_gid == gid) return &ml_groups[i];
    return 0;
}

int getgrnam_r(const char *name, struct group *g, char *buf, unsigned n,
               struct group **res) {
    struct group *f = getgrnam(name);
    size_t need;
    if (!g || !buf || !res) {
        errno = EINVAL;
        return EINVAL;
    }
    if (!f) {
        *res = 0;
        return 0;
    }
    need = strlen(f->gr_name) + 1;
    if (need > n) {
        *res = 0;
        errno = ERANGE;
        return ERANGE;
    }
    *g = *f;
    memcpy(buf, f->gr_name, need);
    g->gr_name = buf;
    *res = g;
    return 0;
}

int getgrgid_r(gid_t gid, struct group *g, char *buf, unsigned n,
               struct group **res) {
    struct group *f = getgrgid(gid);
    size_t need;
    if (!g || !buf || !res) {
        errno = EINVAL;
        return EINVAL;
    }
    if (!f) {
        *res = 0;
        return 0;
    }
    need = strlen(f->gr_name) + 1;
    if (need > n) {
        *res = 0;
        errno = ERANGE;
        return ERANGE;
    }
    *g = *f;
    memcpy(buf, f->gr_name, need);
    g->gr_name = buf;
    *res = g;
    return 0;
}

#endif /* LIBC_PWDGRP_GROUP_H */
