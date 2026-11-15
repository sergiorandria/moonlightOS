/* tests/test_abi_sync.c — KAT: userspace/lib/moonlight.h must emit the
 * kernel V2 UABI numbers (kernel/kinternal.h, the live shared header). A drift
 * here (e.g. V1 seL4-style numbers) makes shell/example ELFs trap wrong:
 * putc(6) hits V2_WAIT, yield(3) hits V2_SEND, send(2) parks the thread.
 *
 * Compile gate: any mismatch is a _Static_assert failure (build breaks
 * loudly instead of shipping a silent ABI skew). Run: gcc -I. -o
 * /tmp/test_abi_sync tests/test_abi_sync.c && /tmp/test_abi_sync
 */
#include <stdio.h>

/* The ONE userspace mirror of the ABI below, included BEFORE kinternal.h: the
 * two headers define the same V2_* names, so a divergent value is a macro
 * redefinition with a different body, which -Werror turns into a hard error
 * instead of a silently wrong syscall number. */
#include "../userspace/include/services/v2_uabi.h"

#include "../kernel/kinternal.h"
#include "../kernel/power.h"
#include "../kernel/sysinfo.h"
#include "../userspace/include/services/sysinfo.h"
#include "../userspace/lib/moonlight.h"
#include "../userspace/shell_exec.h"

/* Syscall numbers (a7): all 9, no gaps for drift to hide in. */
_Static_assert(MOONLIGHT_SYS_YIELD == V2_YIELD, "yield must be V2_YIELD (0)");
_Static_assert(MOONLIGHT_SYS_PUTC == V2_PUTC, "putc must be V2_PUTC (1)");
_Static_assert(MOONLIGHT_SYS_PARK == V2_PARK, "park must be V2_PARK (2)");
_Static_assert(MOONLIGHT_SYS_SEND == V2_SEND, "send must be V2_SEND (3)");
_Static_assert(MOONLIGHT_SYS_RECV == V2_RECV, "recv must be V2_RECV (4)");
_Static_assert(MOONLIGHT_SYS_NOTIFY == V2_NOTIFY, "notify must be V2_NOTIFY (5)");
_Static_assert(MOONLIGHT_SYS_WAIT == V2_WAIT, "wait must be V2_WAIT (6)");
_Static_assert(MOONLIGHT_SYS_INVOKE == V2_INVOKE, "invoke must be V2_INVOKE (7)");
_Static_assert(MOONLIGHT_SYS_ASEND == V2_ASEND, "asend must be V2_ASEND (8)");
_Static_assert(MOONLIGHT_SYS_POWER == V2_POWER, "power must be V2_POWER (9)");

/* V2_POWER action catalog: the shell's do_reset arg is the SBI reset type's
 * action, so a drift here would halt the wrong way. */
_Static_assert(MOONLIGHT_POWER_OFF == V2_POWER_OFF, "poweroff action must match kernel/power.h");
_Static_assert(MOONLIGHT_POWER_REBOOT == V2_POWER_REBOOT, "reboot action must match kernel/power.h");

/* INVOKE sub-ops (a0) exposed by the lib */
_Static_assert(MOONLIGHT_INV_MINT == V2_INV_MINT, "mint op must match");
_Static_assert(MOONLIGHT_INV_GRANT == V2_INV_GRANT, "grant op must match");
_Static_assert(MOONLIGHT_INV_MAP == V2_INV_MAP, "map op must match");
_Static_assert(MOONLIGHT_INV_UNMAP == V2_INV_UNMAP, "unmap op must match");
_Static_assert(MOONLIGHT_INV_REVOKE == V2_INV_REVOKE, "revoke op must match");
_Static_assert(MOONLIGHT_INV_PT_ALLOC == V2_INV_PT_ALLOC, "pt_alloc op must match");
_Static_assert(MOONLIGHT_INV_PT_FREE == V2_INV_PT_FREE, "pt_free op must match");

/* IPC wire bound: the lib transfers up to MOONLIGHT_SEND_WORDS leading
 * words (the message's declared length selects the actual count); longer
 * spans fail INVALID in the kernel (v2_len_ok). */
_Static_assert(MOONLIGHT_SEND_WORDS == V2_MSG_MAX, "send cap must equal V2_MSG_MAX");

/* SYSINFO ABI (R4.2): the kernel and userspace copies of the snapshot struct
 * must have identical size, layout and vocabulary. A drift here silently
 * reinterprets kernel memory as the shell's process table. */
_Static_assert(MOONLIGHT_INV_SYSINFO == V2_INV_SYSINFO, "sysinfo op must match kernel");
_Static_assert(ML_SYSINFO_MAGIC == V2_SYSINFO_MAGIC, "sysinfo magic must match");
_Static_assert(ML_SYSINFO_VERSION == V2_SYSINFO_VERSION, "sysinfo version must match");
_Static_assert(ML_SYSINFO_TASKS == V2_SYSINFO_TASKS, "sysinfo task capacity must match");
_Static_assert(ML_SYSINFO_EPS == V2_SYSINFO_EPS, "sysinfo endpoint capacity must match");
_Static_assert(sizeof(ml_sysinfo_task_t) == sizeof(v2_sysinfo_task_t), "task snapshot layout");
_Static_assert(sizeof(ml_sysinfo_t) == sizeof(v2_sysinfo_t), "snapshot size must match");
_Static_assert(offsetof(ml_sysinfo_t, task) == offsetof(v2_sysinfo_t, task), "task array offset");
_Static_assert(offsetof(ml_sysinfo_t, frames_total) == offsetof(v2_sysinfo_t, frames_total),
               "frames_total offset");
_Static_assert(offsetof(ml_sysinfo_t, ipc_send_queued) == offsetof(v2_sysinfo_t, ipc_send_queued),
               "ipc queue offset");
_Static_assert(offsetof(ml_sysinfo_task_t, sepc) == offsetof(v2_sysinfo_task_t, sepc), "task pc offset");
_Static_assert(ML_TASK_RUNNABLE == T_RUNNABLE && ML_TASK_PARKED == T_PARKED &&
                   ML_TASK_BLOCKED == T_BLOCKED && ML_TASK_DEAD == T_DEAD,
               "thread state codes must match");
_Static_assert(ML_WAIT_NONE == V2_WK_NONE && ML_WAIT_SEND == V2_WK_SEND &&
                   ML_WAIT_RECV == V2_WK_RECV && ML_WAIT_IRQ == V2_WK_WAIT,
               "wait-kind codes must match");

/* services/v2_uabi.h geometry: the partition the kernel actually enforces
 * (v2_u_range_ok) and the descriptor layout V2_INV_DMA_SUBMIT copies in. A
 * drift here validates buffers the kernel rejects, or names the wrong words. */
_Static_assert(ML_U_FRAME_BASE == V2_U_FRAME_BASE, "frame window base must match kernel/ipc.h");
_Static_assert(ML_U_FRAME_END == V2_U_FRAME_END, "frame window end must match kernel/ipc.h");
_Static_assert(ML_U_FRAME_VA(0) == ML_U_FRAME_BASE, "vpn 0 maps at the window base");
_Static_assert(ML_U_FRAME_VA(16) == ML_U_FRAME_BASE + 16UL * 4096UL, "vpn N maps at base + N*4096");
_Static_assert(sizeof(v2_dma_desc_t) == sizeof(v2_dma_desc), "DMA descriptor size must match kernel");
_Static_assert(V2_DMA_DIR_TO_DEV == 0u && V2_DMA_DIR_FROM_DEV == 1u, "DMA directions must match kernel");

/* Second header, same numbers: shell_exec.h duplicates the INVOKE numbers
 * for the SPAWN/FORK/EXEC wrappers — drift here traps wrong the same way. */
_Static_assert(V2_INVOKE == 7, "shell_exec INVOKE must be 7");
_Static_assert(V2_INV_SPAWN == 9, "shell_exec SPAWN must be 9");
_Static_assert(V2_INV_FORK == 10, "shell_exec FORK must be 10");
_Static_assert(V2_INV_EXEC == 11, "shell_exec EXEC must be 11");

int main(void)
{
    printf("ABI sync ok: yield=%d putc=%d park=%d send=%d recv=%d notify=%d wait=%d invoke=%d sendwords=%d\n",
           MOONLIGHT_SYS_YIELD, MOONLIGHT_SYS_PUTC, MOONLIGHT_SYS_PARK, MOONLIGHT_SYS_SEND, MOONLIGHT_SYS_RECV,
           MOONLIGHT_SYS_NOTIFY, MOONLIGHT_SYS_WAIT, MOONLIGHT_SYS_INVOKE, MOONLIGHT_SEND_WORDS);
    return 0;
}
