/*
 * pwdgrp_user.h - passwd lookup and reentrant copies.
 *
 * Verbatim split from pwdgrp.c; included only by pwdgrp.c in the
 * libc single-TU build. Not standalone: shares user/group tables
 * and helpers defined in earlier unity headers.
 */
#ifndef LIBC_PWDGRP_USER_H
#define LIBC_PWDGRP_USER_H

struct passwd *getpwnam(const char *name) {
    int i;
    if (!name) return 0;
    for (i = 0; i < 2; i++)
        if (strcmp(name, ml_users[i].pw_name) == 0) return &ml_users[i];
    return 0;
}

struct passwd *getpwuid(uid_t uid) {
    int i;
    for (i = 0; i < 2; i++)
        if (ml_users[i].pw_uid == uid) return &ml_users[i];
    return 0;
}

static int ml_copy_passwd(struct passwd *dst, const struct passwd *src,
                          char *buf, unsigned n) {
    size_t need = strlen(src->pw_name) + strlen(src->pw_passwd) +
                  strlen(src->pw_gecos) + strlen(src->pw_dir) +
                  strlen(src->pw_shell) + 5;
    char *p;
    if (need > n) {
        errno = ERANGE;
        return ERANGE;
    }
    p = buf;
    *dst = *src;
    dst->pw_name = p;
    p += strlen(src->pw_name) + 1;
    memcpy(dst->pw_name, src->pw_name, strlen(src->pw_name) + 1);
    dst->pw_passwd = p;
    p += strlen(src->pw_passwd) + 1;
    memcpy(dst->pw_passwd, src->pw_passwd,
           strlen(src->pw_passwd) + 1);
    dst->pw_gecos = p;
    p += strlen(src->pw_gecos) + 1;
    memcpy(dst->pw_gecos, src->pw_gecos, strlen(src->pw_gecos) + 1);
    dst->pw_dir = p;
    p += strlen(src->pw_dir) + 1;
    memcpy(dst->pw_dir, src->pw_dir, strlen(src->pw_dir) + 1);
    dst->pw_shell = p;
    memcpy(dst->pw_shell, src->pw_shell, strlen(src->pw_shell) + 1);
    return 0;
}

int getpwnam_r(const char *name, struct passwd *pw, char *buf,
               unsigned n, struct passwd **res) {
    struct passwd *f = getpwnam(name);
    if (!pw || !buf || !res) {
        errno = EINVAL;
        return EINVAL;
    }
    if (!f) {
        *res = 0;
        return 0;
    }
    if (ml_copy_passwd(pw, f, buf, n) != 0) {
        *res = 0;
        return ERANGE;
    }
    *res = pw;
    return 0;
}

int getpwuid_r(uid_t uid, struct passwd *pw, char *buf, unsigned n,
               struct passwd **res) {
    struct passwd *f = getpwuid(uid);
    if (!pw || !buf || !res) {
        errno = EINVAL;
        return EINVAL;
    }
    if (!f) {
        *res = 0;
        return 0;
    }
    if (ml_copy_passwd(pw, f, buf, n) != 0) {
        *res = 0;
        return ERANGE;
    }
    *res = pw;
    return 0;
}

#endif /* LIBC_PWDGRP_USER_H */
