/* power.c - machine lifecycle: V2_POWER -> SBI System Reset Extension.
 *
 * The shell (tid 1, V2_T_INIT - the machine's init/application) is the only
 * intended caller; sys_power() refuses every other thread so a driver or
 * service bug can never halt the machine. A successful SRST does not
 * return; a return here means the firmware refused (SBI_ERR_*), which is
 * logged and handed back to the caller as a negative rc.
 *
 * No device is touched: SRST is served by OpenSBI's generic platform, so
 * there is no finisher MMIO cap to mint or validate here. */
#include <stdint.h>

#include "kinternal.h"
#include "power.h"

/* SBI standard-extension call: a7 = EID, a6 = FID, a0/a1 = args. Mirrors
 * console.c's legacy helper; SRST is a standard extension (EID >= 0x10), so
 * the same register convention applies. */
static long sbi_srst(long fid, long a0, long a1)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a6 asm("a6") = fid;
    register long r_a7 asm("a7") = (long)V2_SBI_EXT_SRST;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a6), "r"(r_a7) : "memory");
    return r_a0;
}

void v2_machine_reset(void)
{
    kputs("WDOG: no progress; issuing cold reset\n");
    (void)sbi_srst((long)V2_SBI_SRST_FID_SYSTEM_RESET, (long)V2_SBI_RESET_TYPE_COLD_REBOOT,
                   (long)V2_SBI_RESET_REASON_NONE);
    /* Firmware refused: never return into a wedged scheduler. */
    kputs("WDOG: SRST refused; parking hart\n");
    for (;;)
        asm volatile("wfi");
}

void sys_power(void)
{
    uint64_t action = threads[cur].regs[10]; /* a0 */
    uint64_t reset_type = 0;
    long rc = V2_ERR_INVALID;

    /* Advance past the ecall first: if SRST is refused we return to U-mode
     * and must not re-execute the request in a fault loop. */
    threads[cur].sepc += 4;

    if ((unsigned long)cur != (unsigned long)V2_T_INIT)
    {
        kputs("POWER: denied\n");
    }
    else if (!v2_power_srst_args(action, &reset_type))
    {
        kputs("POWER: bad action\n");
    }
    else
    {
        kputs(reset_type == V2_SBI_RESET_TYPE_SHUTDOWN ? "POWER: shutdown requested\n"
                                                       : "POWER: reboot requested\n");
        rc = sbi_srst((long)V2_SBI_SRST_FID_SYSTEM_RESET, (long)reset_type, (long)V2_SBI_RESET_REASON_NONE);
        /* A successful SRST does not return; reaching here means the
         * firmware refused the request. */
        kputs("POWER: srst refused\n");
    }
    threads[cur].regs[10] = (uint64_t)rc;
}
