/*
 * resource_limits.h - stored rlimit table and get/set operations.
 *
 * Verbatim split from resource.c; included only by resource.c in
 * the libc single-TU build. Not standalone: shares the stored
 * rlimit table defined in earlier unity headers.
 */
#ifndef LIBC_RESOURCE_LIMITS_H
#define LIBC_RESOURCE_LIMITS_H

static struct rlimit ml_limits[16] = {
    {RLIM_INFINITY, RLIM_INFINITY}, /* CPU */
    {RLIM_INFINITY, RLIM_INFINITY}, /* FSIZE */
    {RLIM_INFINITY, RLIM_INFINITY}, /* DATA */
    {8 * 1024 * 1024, RLIM_INFINITY}, /* STACK */
    {0, 0}, /* CORE */
    {RLIM_INFINITY, RLIM_INFINITY}, /* RSS */
    {0, 0},
    {16, 16}, /* NOFILE */
    {0, 0},
    {RLIM_INFINITY, RLIM_INFINITY}, /* AS */
};

int getrlimit(int res, struct rlimit *r) {
    if (!r || res < 0 || res > 9) {
        errno = EINVAL;
        return -1;
    }
    *r = ml_limits[res];
    return 0;
}

int setrlimit(int res, const struct rlimit *r) {
    if (!r || res < 0 || res > 9) {
        errno = EINVAL;
        return -1;
    }
    if (r->rlim_cur > r->rlim_max) {
        errno = EINVAL;
        return -1;
    }
    ml_limits[res] = *r;
    return 0;
}

#endif /* LIBC_RESOURCE_LIMITS_H */
