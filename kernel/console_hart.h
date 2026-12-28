/*
 * console_hart.h - hart start, IPI and timer SBI calls.
 *
 * Verbatim split from console.c; included only by console.c in the
 * kernel single-TU build. Not standalone: shares SBI helper, log
 * ring and boot-log flag defined in earlier unity headers.
 */
#ifndef CONSOLE_HART_H
#define CONSOLE_HART_H

/* SBI HSM hart_start (EID 0x48534D "HSM", FID 0): start hart at
 * start_addr with opaque in a1. Returns SBI error code (0 = started). */
long sbi_hart_start(unsigned long hart, unsigned long start_addr, unsigned long opaque)
{
    return sbi_ecall(0x48534DL, 0, (long)hart, (long)start_addr, (long)opaque);
}

/* SBI sPI send_ipi (EID 0x735049 "sPI", FID 0): raise SSIP on each
 * hart in mask (base 0; V2_SMP_MAX_HARTS <= 8 so the mask fits). NOT
 * legacy EID 0 - that is set_timer, and a mask-as-time_value there
 * arms an instant timer storm on the caller (bit QEMU live once).
 * Shootdown hint only: errors ignored, gen check is the backstop. */
long sbi_send_ipi(unsigned long hart_mask)
{
    return sbi_ecall(0x735049L, 0, (long)hart_mask, 0, 0);
}

void sbi_set_timer(uint64_t stime)
{
    sbi_ecall(SBI_SET_TIMER, 0, (long)stime, (long)(stime >> 32), 0);
}

#endif /* CONSOLE_HART_H */
