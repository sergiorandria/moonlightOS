/* userspace/sh/shell_power.c - the shell's machine power hook.
 *
 * shell_core.h declares moonsh_system_reset() weak: the host-sim builds
 * leave it NULL, so the `poweroff`/`reboot` builtins print their fallback
 * text (tests/test_shell.c pins that path). moonsh.elf links THIS strong
 * definition, so those same builtins reach the kernel's V2_POWER syscall
 * (SBI System Reset Extension) and actually halt/reset the machine.
 *
 * do_reset: 0 = poweroff, 1 = reboot (shell_core.h cmd_poweroff/cmd_reboot).
 * On success the machine halts and this never returns.
 */
#include "../lib/moonlight.h"

/* NOT declared weak here (and shell_core.h is deliberately not included):
 * a weak declaration in this TU would weaken the definition too, leaving
 * shell_core.h's `if (moonsh_system_reset)` false. This TU provides the one
 * strong symbol the shell resolves against. */
void moonsh_system_reset(int do_reset)
{
    (void)moonlight_power(do_reset ? MOONLIGHT_POWER_REBOOT : MOONLIGHT_POWER_OFF);
}
