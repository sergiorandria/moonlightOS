/*
 * kboot_enter.h - benchmark hook, secondary harts and scheduler entry.
 *
 * Verbatim split from kboot.c; included only inside kboot in kboot.c.
 */
#ifndef KBOOT_ENTER_H
#define KBOOT_ENTER_H

    /* Boot complete: silence verbose logging. */
    boot_log_enabled = 0;

    /* Microbenchmarks (no-op unless BENCH=1); probes see real cap tables. */
    kbench();

    smp_start_secondaries();
    /* Boot complete - enter scheduler (locked pick; see sched.c) */
    kputs("v2: entering U-mode\n");
    smp_first_enter();

#endif /* KBOOT_ENTER_H */
