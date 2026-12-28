/*
 * pwdgrp_enum.h - passwd and group enumeration with file fallback.
 *
 * Verbatim split from pwdgrp.c; included only by pwdgrp.c in the
 * libc single-TU build. Not standalone: shares user/group tables
 * and helpers defined in earlier unity headers.
 */
#ifndef LIBC_PWDGRP_ENUM_H
#define LIBC_PWDGRP_ENUM_H

/* ---- enumeration over /etc/passwd + /etc/group (static fallback) ---- */

#include <stdio.h>
#include <stdlib.h>

static FILE *ml_pw_fp = 0;
static int ml_pw_idx = 0;
static FILE *ml_gr_fp = 0;
static int ml_gr_idx = 0;
static struct passwd ml_pw_cur;
static char ml_pw_buf[256];
static struct group ml_gr_cur;
static char ml_gr_buf[256];
static char *ml_gr_mems[17];

static int ml_parse_passwd(const char *line, struct passwd *pw, char *buf,
                           size_t n) {
    char *f[7];
    int i = 0;
    size_t need = strlen(line) + 1;
    char *p;
    if (need > n) {
        errno = ERANGE;
        return -1;
    }
    memcpy(buf, line, need);
    f[0] = buf;
    for (i = 1; i < 7; i++) f[i] = 0;
    i = 0;
    for (p = buf; *p && i < 7; p++) {
        if (*p == ':') {
            *p = '\0';
            if (++i < 7) f[i] = (char *)p + 1;
        }
    }
    if (!f[0][0] || !f[2] || !f[3]) return -1;
    pw->pw_name = f[0];
    pw->pw_passwd = f[1] ? f[1] : (char *)"";
    pw->pw_uid = (uid_t)strtoul(f[2], 0, 10);
    pw->pw_gid = (gid_t)strtoul(f[3], 0, 10);
    pw->pw_gecos = f[4] ? f[4] : (char *)"";
    pw->pw_dir = f[5] && f[5][0] ? f[5] : (char *)"/";
    pw->pw_shell = f[6] && f[6][0] ? f[6] : (char *)"";
    return 0;
}

static int ml_parse_group(const char *line, struct group *g, char *buf,
                          size_t n) {
    char *f[4];
    int i = 0, nm = 0;
    size_t need = strlen(line) + 1;
    char *p;
    char *mem;
    if (need > n) {
        errno = ERANGE;
        return -1;
    }
    memcpy(buf, line, need);
    f[0] = buf;
    for (i = 1; i < 4; i++) f[i] = 0;
    i = 0;
    for (p = buf; *p && i < 4; p++) {
        if (*p == ':') {
            *p = '\0';
            if (++i < 4) f[i] = (char *)p + 1;
        }
    }
    if (!f[0][0] || !f[2]) return -1;
    g->gr_name = f[0];
    g->gr_passwd = f[1] ? f[1] : (char *)"";
    g->gr_gid = (gid_t)strtoul(f[2], 0, 10);
    g->gr_mem = ml_gr_mems;
    if (f[3] && f[3][0]) {
        mem = f[3];
        while (*mem && nm < 16) {
            char *comma = strchr(mem, ',');
            if (comma) *comma = '\0';
            ml_gr_mems[nm++] = mem;
            if (!comma) break;
            mem = comma + 1;
        }
    }
    ml_gr_mems[nm] = 0;
    return 0;
}

void setpwent(void) {
    if (ml_pw_fp) fclose(ml_pw_fp);
    ml_pw_fp = fopen("/etc/passwd", "r");
    ml_pw_idx = 0;
}

void endpwent(void) {
    if (ml_pw_fp) fclose(ml_pw_fp);
    ml_pw_fp = 0;
    ml_pw_idx = 0;
}

struct passwd *getpwent(void) {
    if (ml_pw_fp) {
        char line[256];
        while (fgets(line, sizeof(line), ml_pw_fp)) {
            if (line[0] == '#' || line[0] == '\n') continue;
            line[strcspn(line, "\n")] = '\0';
            if (ml_parse_passwd(line, &ml_pw_cur, ml_pw_buf,
                                sizeof(ml_pw_buf)) == 0)
                return &ml_pw_cur;
        }
        return 0;
    }
    if (ml_pw_idx < 2) return &ml_users[ml_pw_idx++];
    return 0;
}

void setgrent(void) {
    if (ml_gr_fp) fclose(ml_gr_fp);
    ml_gr_fp = fopen("/etc/group", "r");
    ml_gr_idx = 0;
}

void endgrent(void) {
    if (ml_gr_fp) fclose(ml_gr_fp);
    ml_gr_fp = 0;
    ml_gr_idx = 0;
}

struct group *getgrent(void) {
    if (ml_gr_fp) {
        char line[256];
        while (fgets(line, sizeof(line), ml_gr_fp)) {
            if (line[0] == '#' || line[0] == '\n') continue;
            line[strcspn(line, "\n")] = '\0';
            if (ml_parse_group(line, &ml_gr_cur, ml_gr_buf,
                               sizeof(ml_gr_buf)) == 0)
                return &ml_gr_cur;
        }
        return 0;
    }
    if (ml_gr_idx < 2) return &ml_groups[ml_gr_idx++];
    return 0;
}

#endif /* LIBC_PWDGRP_ENUM_H */
