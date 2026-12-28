/*
 * fenv_state.h - soft rounding mode, exception flags and round accessor.
 *
 * Verbatim split from fenv.c; included only by fenv.c in the libc
 * single-TU build. Not standalone: shares rounding and exception
 * cells defined in earlier unity headers.
 */
#ifndef LIBC_FENV_STATE_H
#define LIBC_FENV_STATE_H

static unsigned ml_round_mode = FE_TONEAREST;
static unsigned ml_excepts;

int __ml_fenv_round(void) { return (int)ml_round_mode; }

#endif /* LIBC_FENV_STATE_H */
