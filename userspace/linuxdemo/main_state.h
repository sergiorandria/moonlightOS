/*
 * main_state.h - demo writable buffers for Linux ABI structures.
 *
 * Verbatim split from linuxdemo/main.c; included only by main.c in the linuxdemo single-TU build.
 */
#ifndef LINUXDEMO_MAIN_STATE_H
#define LINUXDEMO_MAIN_STATE_H

/* One Linux syscall. Three args is all the demo needs, and matches the
 * rv64 convention exactly (a7 number, a0-a2 args, a0 result). */
/* Touch a .bss object so the image has a writable segment: the loader derives
 * the program break from the writable segments, and brk(0) must have a real
 * answer to report. */
static volatile char demo_bss[32];

/* uname(2) buffer: struct utsname is six 65-byte fields. In .bss so the
 * writable segment stays non-empty and the copy-out target is a real page. */
static char demo_uts[LIN_UTS_BYTES];

/* struct sigaction: handler, flags, restorer, mask (rv64). */
static unsigned long demo_sa[4];

/* struct timespec: tv_sec, tv_nsec. */
static unsigned long demo_ts[2];
static unsigned long demo_res[2];

/* struct rlimit64: soft, hard. */
static unsigned long demo_rl[2];
static unsigned long demo_rl_as[2];

#endif /* LINUXDEMO_MAIN_STATE_H */
