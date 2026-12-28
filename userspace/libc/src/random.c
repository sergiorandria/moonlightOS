/* libc random: getrandom/getentropy over the vault entropy service
 * (EP8 ENTROPY_REQ, fresh DRBG bytes per block) + arc4random family. */
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <stdint.h>
#include <bits/ml_sys.h>

long __ml_ret(long r);

/* Vault entropy service (EP8, tag 12): each request consumes 32 fresh
 * production-DRBG bytes exactly once (v2_main_entropy.h). Numbers mirror
 * services/v2_uabi.h (SEND=3, RECV=4, INVOKE=7, INV_SELF=21); the libc
 * include path cannot see that header, so they are pinned here. */
#define ML_V2_SEND 3L
#define ML_V2_RECV 4L
#define ML_V2_INVOKE 7L
#define ML_V2_INV_SELF 21L
#define ML_ENTROPY_REQ 12UL
#define ML_VAULT_TID 8UL
#define ML_VAULT_QUBE 6UL

/* RECV with sender/qube capture: __ml_raw6 cannot model the a1/a2
 * returns, so this is the v2_uabi u_recv shape kept local. */
static long ml_recv_words(unsigned long ep, uint64_t *buf, unsigned long cap,
                          unsigned long *sender, unsigned long *qube)
{
#if defined(__riscv)
    register long r_a0 asm("a0") = (long)ep;
    register long r_a1 asm("a1") = (long)buf;
    register long r_a2 asm("a2") = (long)cap;
    register long r_a3 asm("a3") = 0;
    register long r_a7 asm("a7") = ML_V2_RECV;
    asm volatile("ecall"
                 : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3)
                 : "r"(r_a7)
                 : "memory");
    *sender = (unsigned long)r_a1;
    *qube = (unsigned long)r_a2;
    return r_a0;
#else
    (void)ep;
    (void)buf;
    (void)cap;
    *sender = 0;
    *qube = 0;
    return -1; /* host-sim: no vault */
#endif
}

ssize_t getrandom(void *buf, size_t n, unsigned flags) {
    unsigned char *out = buf;
    size_t filled = 0;
    long self;
    if (!buf && n > 0) {
        errno = EFAULT;
        return -1;
    }
    if (flags & ~3u) {
        errno = EINVAL;
        return -1;
    }
    if (n == 0) return 0;
    self = __ml_raw6(ML_V2_INVOKE, ML_V2_INV_SELF, 0, 0, 0, 0, 0);
    if (self < 0) {
        errno = ENOSYS; /* host-sim / no kernel invoke path */
        return -1;
    }
    while (filled < n) {
        uint64_t req[4] = {ML_ENTROPY_REQ, 0, 0, 0};
        uint64_t rep[4] = {0, 0, 0, 0};
        unsigned long sender = 0, qube = 0;
        unsigned long i;
        long rc = __ml_raw6(ML_V2_SEND, (long)ML_VAULT_TID, (long)req, 4, 0, 0, 0);
        long rn;
        size_t chunk;
        if (rc < 0) {
            errno = EIO;
            return filled > 0 ? (ssize_t)filled : -1;
        }
        rn = ml_recv_words((unsigned long)self, rep, 4, &sender, &qube);
        if (rn != 4 || sender != ML_VAULT_TID || qube != ML_VAULT_QUBE) {
            errno = EIO; /* short/foreign reply: never trust partial bytes */
            return filled > 0 ? (ssize_t)filled : -1;
        }
        chunk = n - filled < 32 ? n - filled : 32;
        for (i = 0; i < chunk; i++) /* bound: 32 bytes per block */
            out[filled + i] = (unsigned char)(rep[i >> 3] >> (8 * (i & 7)));
        filled += chunk;
    }
    return (ssize_t)filled;
}

int getentropy(void *buf, size_t n) {
    ssize_t r;
    if (n > 256) {
        errno = EIO;
        return -1;
    }
    r = getrandom(buf, n, 0);
    return r < 0 ? -1 : 0;
}

static uint64_t ml_arc4_state[2] = {0x8a5cd789635d2d2full,
                                    0x9e3779b97f4a7c15ull};
static int ml_arc4_seeded = 0;

static void ml_arc4_seed(void) {
    char tmp[32];
    size_t i;
    if (ml_arc4_seeded) return;
    if (getrandom(tmp, sizeof(tmp), 0) == (ssize_t)sizeof(tmp)) {
        for (i = 0; i < 8; i++) {
            ml_arc4_state[0] =
                ml_arc4_state[0] * 6364136223846793005ull +
                (uint64_t)(unsigned char)tmp[i];
            ml_arc4_state[1] ^= (uint64_t)(unsigned char)tmp[8 + i]
                                << (8 * (i % 8));
        }
    }
    if (ml_arc4_state[0] == 0 && ml_arc4_state[1] == 0)
        ml_arc4_state[1] = 0x9e3779b97f4a7c15ull;
    ml_arc4_seeded = 1;
}

uint32_t arc4random(void) {
    uint64_t x, y;
    ml_arc4_seed();
    x = ml_arc4_state[0];
    y = ml_arc4_state[1];
    x ^= x << 23;
    x ^= x >> 17;
    x ^= y ^ (y >> 26);
    ml_arc4_state[0] = y;
    ml_arc4_state[1] = x;
    return (uint32_t)(x + y);
}

void arc4random_buf(void *buf, size_t n) {
    size_t i;
    char *p = buf;
    if (!buf) return;
    for (i = 0; i < n; i++) {
        if ((i & 3) == 0) {
            uint32_t v = arc4random();
            memcpy(p + i, &v, n - i >= 4 ? 4 : n - i);
            i += (n - i >= 4 ? 4 : n - i) - 1;
        }
    }
}

uint32_t arc4random_uniform(uint32_t bound) {
    /* Rejection sampling (unbiased). */
    uint32_t m = -bound % bound, v;
    if (bound < 2) return 0;
    do {
        v = arc4random();
    } while (v < m);
    return v % bound;
}
