/*
 * fenv_round.h - rounding-mode get and set with fcsr mirroring.
 *
 * Verbatim split from fenv.c; included only by fenv.c in the libc
 * single-TU build. Not standalone: shares rounding and exception
 * cells defined in earlier unity headers.
 */
#ifndef LIBC_FENV_ROUND_H
#define LIBC_FENV_ROUND_H

int fegetround(void) { return (int)ml_round_mode; }

int fesetround(int mode) {
    if (mode != FE_TONEAREST && mode != FE_DOWNWARD && mode != FE_UPWARD &&
        mode != FE_TOWARDZERO) {
        errno = EINVAL;
        return -1;
    }
    ml_round_mode = (unsigned)mode;
#ifdef __riscv
    /* Mirror into fcsr.frm (bits 7:5) so hardware ops agree. */
    __asm__ volatile(
        "csrrc zero, fcsr, %0\n"
        "csrs fcsr, %1\n" ::"r"(0xE0u),
        "r"(((unsigned)mode) << 5)
        : "memory");
#endif
    return 0;
}

#endif /* LIBC_FENV_ROUND_H */
