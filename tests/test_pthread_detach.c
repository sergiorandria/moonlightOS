/* tests/test_pthread_detach.c - detached-thread reaping (host model).
 *
 * Links the real libc pthread.c host-sim branch (not the host pthread
 * library): thread slots, detach bookkeeping and ml_reap() are the code
 * under test. R3.4/N4: detached threads used to keep their slot forever,
 * so the 17th create returned EAGAIN even after the first 16 had exited.
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

static volatile int runs;

static void *worker(void *arg)
{
    (void)arg;
    __atomic_add_fetch(&runs, 1, __ATOMIC_RELAXED);
    return (void *)(intptr_t)0x5a;
}

/* Bounded wait: host threads are preemptively scheduled; sched_yield is
 * the portable hint. */
static int wait_runs(int n)
{
    long i;
    for (i = 0; i < 200000000L; i++)
    {
        if (__atomic_load_n(&runs, __ATOMIC_RELAXED) >= n)
            return 0;
        sched_yield();
    }
    return -1;
}

/* Strong host identity for the errno table (the weak fallback is 0). */
int gettid(void)
{
    return (int)(unsigned long)pthread_self();
}

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

int main(void)
{
    pthread_t th[16];
    int i;

    /* Fill the table with detached threads and let them exit. */
    for (i = 0; i < 16; i++)
    {
        CHECK(pthread_create(&th[i], 0, worker, 0) == 0);
        CHECK(pthread_detach(th[i]) == 0);
    }
    CHECK(wait_runs(16) == 0);

    /* A fresh create must reap the exited detached slots instead of
     * returning EAGAIN. */
    {
        pthread_t t;
        CHECK(pthread_create(&t, 0, worker, 0) == 0);
        CHECK(pthread_detach(t) == 0);
        CHECK(wait_runs(17) == 0);
    }

    /* Sequential detach cycles: each create reaps the previous slot. */
    for (i = 0; i < 40; i++)
    {
        pthread_t t;
        CHECK(pthread_create(&t, 0, worker, 0) == 0);
        CHECK(pthread_detach(t) == 0);
        CHECK(wait_runs(18 + i) == 0);
    }

    /* PTHREAD_CREATE_DETACHED attribute path (no explicit detach). */
    {
        pthread_attr_t a;
        pthread_t t;
        CHECK(pthread_attr_init(&a) == 0);
        CHECK(pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED) == 0);
        CHECK(pthread_create(&t, &a, worker, 0) == 0);
        CHECK(pthread_attr_destroy(&a) == 0);
        CHECK(wait_runs(58) == 0);
    }

    /* Detach after the thread has already finished: the slot must be
     * reclaimable and EINVAL must not leak it. */
    {
        pthread_t t;
        CHECK(pthread_create(&t, 0, worker, 0) == 0);
        CHECK(wait_runs(59) == 0);
        CHECK(pthread_detach(t) == 0);
        CHECK(pthread_create(&t, 0, worker, 0) == 0);
        CHECK(pthread_detach(t) == 0);
        CHECK(wait_runs(60) == 0);
    }

    /* Joinable threads still return their result and free the slot. */
    {
        pthread_t t;
        void *r = 0;
        CHECK(pthread_create(&t, 0, worker, 0) == 0);
        CHECK(pthread_join(t, &r) == 0);
        CHECK(r == (void *)(intptr_t)0x5a);
    }

    printf("PASS: test_pthread_detach\n");
    return 0;
}
