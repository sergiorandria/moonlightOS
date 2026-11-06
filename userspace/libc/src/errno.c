/* libc errno + raw-return folding.
 *
 * R3.3: errno is per-thread. The libc runs real threads (pthread.c), and
 * a single global let one thread's failed syscall change another's error.
 * The kernel/OS thread id is the key: a bounded table maps tid -> cell.
 * gettid is a syscall on target (unistd.c) and is overridden by tests;
 * the weak fallback (tid 0) keeps single-threaded host modules linking.
 *
 * The table is bounded because concurrent threads are bounded
 * (ML_PTHREAD_MAX = 16); pthread exit paths call __ml_errno_forget so a
 * reused tid never inherits stale errno and dead threads do not leak
 * slots. If the table were ever full, slot 0 is shared rather than
 * failing an allocation - a documented degradation, not memory-unsafe.
 */
#include <errno.h>
#include <bits/ml_sys.h>

#define ML_ERRNO_SLOTS 64

typedef struct {
    int tid;
    int value;
    void *tls; /* one private pointer per thread (strtok scan state) */
} ml_errno_slot_t;

static ml_errno_slot_t ml_errno_tab[ML_ERRNO_SLOTS];
static volatile int ml_errno_lock = 0;

__attribute__((weak)) int gettid(void) { return 0; }

static void ml_errno_take(void) {
    while (__atomic_exchange_n(&ml_errno_lock, 1, __ATOMIC_ACQUIRE)) {
        /* a handful of instructions; the holder is not allocating */
    }
}

static void ml_errno_give(void) {
    __atomic_store_n(&ml_errno_lock, 0, __ATOMIC_RELEASE);
}

static int ml_errno_claim(void) {
    int tid = gettid();
    int i, found = -1, empty = -1;
    ml_errno_take();
    for (i = 0; i < ML_ERRNO_SLOTS; i++) {
        if (ml_errno_tab[i].tid == tid) {
            found = i;
            break;
        }
        if (empty < 0 && ml_errno_tab[i].tid == 0) empty = i;
    }
    if (found < 0) {
        found = (empty >= 0) ? empty : 0;
        ml_errno_tab[found].tid = tid;
        ml_errno_tab[found].value = 0; /* thread starts at errno 0 */
        ml_errno_tab[found].tls = 0;
    }
    ml_errno_give();
    return found;
}

int *__errno_location(void) { return &ml_errno_tab[ml_errno_claim()].value; }

/* One per-thread pointer cell, keyed by the same slot as errno. Used by
 * legacy APIs whose C signature forces static state (strtok). */
void **__ml_tls_ptr(void) { return &ml_errno_tab[ml_errno_claim()].tls; }

/* Thread-exit hook (pthread.c): release this tid's cell. */
void __ml_errno_forget(void) {
    int tid = gettid();
    int i;
    ml_errno_take();
    for (i = 0; i < ML_ERRNO_SLOTS; i++) {
        if (ml_errno_tab[i].tid == tid) {
            ml_errno_tab[i].tid = 0;
            ml_errno_tab[i].value = 0;
            ml_errno_tab[i].tls = 0;
            break;
        }
    }
    ml_errno_give();
}

long __ml_ret(long r) {
    if (r < 0 && r >= -4095) {
        errno = (int)-r;
        return -1;
    }
    return r;
}

long __ml_call6(long nr, long a0, long a1, long a2, long a3, long a4,
                long a5) {
    /* Bounded EAGAIN retry (see ml_sys.h). The yield is the ungated
     * cooperative path: it always runs, so replenish can land. */
    int i;
    long r = __ml_raw6(nr, a0, a1, a2, a3, a4, a5);
    for (i = 0; i < 8 && r == -LX_EAGAIN; i++) {
        __ml_raw6(LX_SYS_sched_yield, 0, 0, 0, 0, 0, 0);
        r = __ml_raw6(nr, a0, a1, a2, a3, a4, a5);
    }
    return r;
}
