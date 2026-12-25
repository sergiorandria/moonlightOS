/* kernel/power.h - machine lifecycle (poweroff / reboot), pure model.
 *
 * The kernel is the machine's authority of last resort. moonsh's `poweroff`
 * and `reboot` builtins reach it through the V2_POWER syscall, and the
 * kernel TU (power.c) issues the SBI System Reset Extension (SRST) from
 * S-mode (OpenSBI serves M-mode). No device window is mapped for this: the
 * finisher write lives in OpenSBI's generic platform, behind SRST, so the
 * caller needs no MMIO capability - only the V2_T_INIT thread may ask.
 *
 * Host-testable (Task TDD): the action catalog and the SRST encoding are
 * pure, so tests/test_power_sbi.c drives the SAME mapping sys_power()
 * consumes. userspace/lib/moonlight.h mirrors the action numbers and
 * tests/test_abi_sync.c pins them.
 */
#ifndef V2_POWER_H
#define V2_POWER_H

#include <stdint.h>

/* V2_POWER actions (a0). */
#define V2_POWER_OFF 0    /* halt the machine (SBI RESET_TYPE_SHUTDOWN) */
#define V2_POWER_REBOOT 1 /* reset the machine (SBI RESET_TYPE_COLD_REBOOT) */

/* SBI System Reset Extension (SRST), EID 0x53525354 ("SRST"). One standard
 * function, sbi_system_reset(reset_type, reset_reason): a SUCCESSFUL call
 * does not return; the return value is only ever an SBI_ERR_* failure. */
#define V2_SBI_EXT_SRST 0x53525354UL
#define V2_SBI_SRST_FID_SYSTEM_RESET 0UL
#define V2_SBI_RESET_TYPE_SHUTDOWN 0UL
#define V2_SBI_RESET_TYPE_COLD_REBOOT 1UL
#define V2_SBI_RESET_REASON_NONE 0UL

/* Kernel watchdog escape hatch (sched.c halt escalation): cold-reset the
 * machine via SRST. Never returns on success; if firmware refuses the
 * call, parks the hart forever rather than returning into a wedged
 * scheduler. Kernel-internal only (power.c); no syscall reaches it. */
void v2_machine_reset(void);

/* Is `action` a lifecycle request the kernel will honour? Fail closed: any
 * value outside the catalog (including a sign-extended negative) is not. */
static inline int v2_power_action_ok(uint64_t action)
{
    return action == V2_POWER_OFF || action == V2_POWER_REBOOT;
}

/* Encode `action` as the SRST reset type. Returns 1 and writes *reset_type
 * on a valid action; returns 0 and writes nothing on an invalid one, or on
 * a NULL out (the caller must then NOT issue the ecall). */
static inline int v2_power_srst_args(uint64_t action, uint64_t *reset_type)
{
    if (!reset_type)
        return 0;
    if (action == V2_POWER_OFF)
    {
        *reset_type = V2_SBI_RESET_TYPE_SHUTDOWN;
        return 1;
    }
    if (action == V2_POWER_REBOOT)
    {
        *reset_type = V2_SBI_RESET_TYPE_COLD_REBOOT;
        return 1;
    }
    return 0;
}

#endif /* V2_POWER_H */
