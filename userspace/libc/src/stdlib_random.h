/*
 * stdlib_random.h - random/initstate and reallocarray.
 *
 * Verbatim split from stdlib.c; included only by stdlib.c in the libc
 * single-TU build. Not standalone: shares helpers and allocator state
 * defined in earlier unity headers.
 */
#ifndef LIBC_STDLIB_RANDOM_H
#define LIBC_STDLIB_RANDOM_H

/* ---- random (xorshift64*: better spread than the LCG rand; still NOT
 * crypto - documented like rand) ---- */

static unsigned long long ml_random_state = 0x853c49e6748fea9bull;

long random(void) {
    unsigned long long x = ml_random_state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    ml_random_state = x;
    return (long)((x * 0x2545F4914F6CDD1Dull >> 11) & 0x7FFFFFFF);
}

void srandom(unsigned seed) {
    ml_random_state = seed ? ((unsigned long long)seed << 32 | seed)
                           : 0x853c49e6748fea9bull;
}

/* initstate/setstate manage the same xorshift word inside the caller's
 * buffer (8 bytes minimum); the returned pointer is the previous state
 * buffer for setstate, or the new one for initstate. */
char *initstate(unsigned seed, char *state, size_t n) {
    if (!state || n < 8) {
        errno = EINVAL;
        return 0;
    }
    srandom(seed);
    memcpy(state, &ml_random_state, 8);
    return state;
}

char *setstate(char *state) {
    static char ml_prev_state[8];
    if (!state) {
        errno = EINVAL;
        return 0;
    }
    memcpy(ml_prev_state, &ml_random_state, 8);
    memcpy(&ml_random_state, state, 8);
    if (ml_random_state == 0) ml_random_state = 0x853c49e6748fea9bull;
    return ml_prev_state;
}

void *reallocarray(void *p, size_t n, size_t sz) {
    if (n != 0 && sz > (size_t)-1 / n) {
        errno = ENOMEM;
        return 0;
    }
    return realloc(p, n * sz);
}

/* ---- mkstemp/mkstemps (unique file via O_CREAT|O_EXCL) ---- */

static const char ml_b62[] =
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

static int ml_mkstemp(char *t, int suffixlen) {
    size_t len, i;
    int tries;
    unsigned long long salt;
    if (!t) {
        errno = EINVAL;
        return -1;
    }
    len = strlen(t);
    if (suffixlen < 0 || len < 6 + (size_t)suffixlen ||
        strcmp(t + len - 6 - (size_t)suffixlen, "XXXXXX") != 0) {
        errno = EINVAL;
        return -1;
    }
    /* Salt from time + pid + a counter (no ASLR/hardware RNG here). */
    salt = (unsigned long long)time(0) ^ ((unsigned long long)getpid()
                                          << 32);
    for (tries = 0; tries < 100; tries++) {
        int fd;
        salt = salt * 6364136223846793005ull + 1442695040888963407ull;
        for (i = 0; i < 6; i++)
            t[len - 6 - (size_t)suffixlen + i] =
                ml_b62[(salt >> (6 * i)) % 62];
        fd = open(t, O_CREAT | O_EXCL | O_RDWR, 0600);
        if (fd >= 0) return fd;
        if (errno != EEXIST) return -1;
    }
    errno = EEXIST;
    return -1;
}

int mkstemp(char *t) { return ml_mkstemp(t, 0); }

int mkstemps(char *t, int suffixlen) { return ml_mkstemp(t, suffixlen); }


#endif /* LIBC_STDLIB_RANDOM_H */
