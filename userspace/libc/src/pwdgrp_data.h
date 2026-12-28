/*
 * pwdgrp_data.h - static user and group tables.
 *
 * Verbatim split from pwdgrp.c; included only by pwdgrp.c in the
 * libc single-TU build. Not standalone: shares user/group tables
 * and helpers defined in earlier unity headers.
 */
#ifndef LIBC_PWDGRP_DATA_H
#define LIBC_PWDGRP_DATA_H

static char *ml_nobody_mem[] = {0};
static char *ml_root_mem[] = {"root", 0};

static struct passwd ml_users[] = {
    {"root", "x", 0, 0, "root", "/", "/bin/sh"},
    {"nobody", "x", 99, 99, "nobody", "/", "/bin/false"},
};

static struct group ml_groups[] = {
    {"root", "x", 0, ml_root_mem},
    {"nobody", "x", 99, ml_nobody_mem},
};

#endif /* LIBC_PWDGRP_DATA_H */
