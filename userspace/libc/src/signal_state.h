/*
 * signal_state.h - signal syscall ids, handler table, masks and hooks.
 *
 * Verbatim split from signal.c; included only by signal.c in the
 * libc single-TU build. Not standalone: shares handler table and
 * signal masks defined in earlier unity headers.
 */
#ifndef LIBC_SIGNAL_STATE_H
#define LIBC_SIGNAL_STATE_H

#define LX_SYS_rt_sigpending 136
#define LX_SYS_rt_sigtimedwait 137
static void (*ml_handlers[NSIG])(int);
static unsigned ml_mask;    /* blocked set, bit (sig-1) */
static unsigned ml_pending; /* raised-while-blocked set */

/* signalfd delivery hook (registered by sysevent.c; NULL when absent). */
static void (*ml_sfd_hook)(int);

/* Full sigset mask without UB shifts (NSIG may equal the word width). */
#define ML_SIG_ALL ((unsigned)(NSIG >= 32 ? 0xFFFFFFFFull : ((1ull << NSIG) - 1ull)))

#endif /* LIBC_SIGNAL_STATE_H */
