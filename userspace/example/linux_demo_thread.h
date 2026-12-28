/*
 * linux_demo_thread.h - in-kernel thread entry wrapper.
 *
 * Verbatim split from linux_demo.c; included only by linux_demo.c in each demo single-TU build.
 */
#ifndef LINUX_DEMO_THREAD_H
#define LINUX_DEMO_THREAD_H
/* In-kernel thread entry (boot.c): run main, park via exit(). The run
 * counter distinguishes scheduler re-entry (counter rises) from console
 * duplication (counter stays 1). */
static int demo_runs = 0;
void linux_demo_main(void) {
    int rc;
    demo_runs++;
    printf("[LINUX-DEMO] run #%d\n", demo_runs);
    rc = main();
    exit(rc);
}

#endif /* LINUX_DEMO_THREAD_H */
