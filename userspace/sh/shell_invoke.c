/* userspace/sh/shell_invoke.c - the shell's raw V2_INVOKE hook.
 *
 * shell_core.h declares moonsh_invoke() weak, like moonsh_system_reset, so the
 * host-sim builds leave it NULL and the `linux` builtin says there is no kernel
 * instead of failing to link. moonsh.elf links THIS strong definition, which
 * forwards to lib/moonlight.c's moonlight_invoke (V2_INVOKE with all four
 * registers live).
 *
 * Only LINUX_SPAWN uses it today: the other invoke ops (GRANT, MAP, ...) go
 * through the typed wrappers in lib/moonlight.h. Keeping the escape hatch in
 * one small TU means an applet that needs a new op does not have to link the
 * whole syscall surface.
 */
#include "../lib/moonlight.h"

/* Not declared weak here: a weak declaration in this TU would weaken the
 * definition too, leaving shell_core.h's `if (moonsh_invoke)` false. */
long moonsh_invoke(uint32_t op, long a1, long a2, long a3)
{
    return moonlight_invoke(op, a1, a2, a3);
}
