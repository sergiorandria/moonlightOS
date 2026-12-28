/*
 * linux_demo_time.h - clock and timeval checks.
 *
 * Verbatim split from linux_demo.c; included only inside main in linux_demo.c. The #line directive preserves CHECK line numbers.
 */
#ifndef LINUX_DEMO_TIME_H
#define LINUX_DEMO_TIME_H
#line 48
    /* time */
    {
        struct timespec ts, res;
        struct timeval tv;
        CHECK(clock_gettime(CLOCK_MONOTONIC, &ts) == 0, "clock_gettime");
        CHECK(clock_getres(CLOCK_MONOTONIC, &res) == 0, "clock_getres");
        CHECK(gettimeofday(&tv, 0) == 0, "gettimeofday");
        printf("[LINUX-DEMO] time %ld.%09ld\n", (long)ts.tv_sec,
               ts.tv_nsec);
    }

#endif /* LINUX_DEMO_TIME_H */
