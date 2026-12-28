/*
 * getopt_state.h - public option globals and permutation state.
 *
 * Verbatim split from getopt.c; included only by getopt.c in the
 * libc single-TU build. Not standalone: shares getopt globals and
 * permutation state defined in earlier unity headers.
 */
#ifndef LIBC_GETOPT_STATE_H
#define LIBC_GETOPT_STATE_H

char *optarg = 0;
int optind = 1;
int opterr = 1;
int optopt = 0;

/* Pending skipped-non-option run [go_first, go_last), option char index
 * inside the current element, stop flag (after "--"), effective argc
 * (shrinks by one when "--" is excised). */
static int go_first = 1;
static int go_last = 1;
static int go_next = 1;
static int go_stop = 0;
static int go_end = -1;

#endif /* LIBC_GETOPT_STATE_H */
