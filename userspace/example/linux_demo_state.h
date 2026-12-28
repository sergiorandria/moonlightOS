/*
 * linux_demo_state.h - fail-fast CHECK macro and int comparator.
 *
 * Verbatim split from linux_demo.c; included only by linux_demo.c in each demo single-TU build.
 */
#ifndef LINUX_DEMO_STATE_H
#define LINUX_DEMO_STATE_H
/* Fail-fast: a NULL/EBADF must never flow into the next call (on a real
 * kernel the fault would wedge the hart - trap loop has no U-mode yet). */
#define CHECK(c, why) do { \
    if (!(c)) { printf("[LINUX-DEMO] FAIL: %s (line %d)\n", why, __LINE__); return 1; } \
} while (0)

static int cmp_int(const void *a, const void *b) {
    return *(const int *)a - *(const int *)b;
}

#endif /* LINUX_DEMO_STATE_H */
