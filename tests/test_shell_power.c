/* tests/test_shell_power.c - the moonsh poweroff/reboot builtins must route
 * to the machine power hook with the right action.
 *
 * The shipped moonsh.elf links userspace/sh/shell_power.c, which provides a
 * STRONG moonsh_system_reset() that issues the V2_POWER syscall (kernel SBI
 * SRST). shell_core.h's hook is weak, so the host-sim build normally leaves
 * it NULL and the builtins print fallback text (tests/test_moonsh_busybox.c
 * pins that path). Here we provide the strong hook, mirroring the shipping
 * ELF, and assert the builtins take the REAL branch with action 0 (poweroff) /
 * 1 (reboot) - the exact value shell_power.c passes to moonlight_power().
 *
 * Run: gcc -O2 -no-pie -o /tmp/test_shell_power tests/test_shell_power.c \
 *          && /tmp/test_shell_power
 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static char out_buf[4096];
static int out_len;

void shell_platform_write(const char *s, int len)
{
    for (int i = 0; i < len; i++)
    {
        if (out_len < (int)sizeof(out_buf) - 1)
            out_buf[out_len++] = s[i];
    }
    out_buf[out_len] = '\0';
}

int moonlight_putc(char c)
{
    shell_platform_write(&c, 1);
    return (int)(unsigned char)c;
}

int moonlight_yield(void)
{
    return 0;
}

#include "../userspace/sh/shell_core.h"

/* Stand-in for userspace/sh/shell_power.c: records the action the builtins
 * pass, instead of trapping into the kernel. */
static int power_calls;
static int power_action;

void moonsh_system_reset(int do_reset)
{
    power_calls++;
    power_action = do_reset;
}

static void reset_out(void)
{
    out_len = 0;
    out_buf[0] = '\0';
}

int main(void)
{
    shell_test_reset();

    /* poweroff -> action 0, and the REAL branch ("powering off..."), not the
     * NULL-hook fallback ("poweroff: no kernel power hook"). */
    reset_out();
    power_calls = 0;
    power_action = -1;
    shell_exec_line("poweroff");
    assert(power_calls == 1 && "poweroff must call the hook exactly once");
    assert(power_action == 0 && "poweroff must pass action 0 (shutdown)");
    assert(strstr(out_buf, "powering off") != NULL && "poweroff must take the real branch");
    assert(strstr(out_buf, "no kernel power hook") == NULL && "poweroff must not hit the fallback");
    printf("PASS: 'poweroff' -> hook(0), real branch\n");

    /* reboot -> action 1, real branch ("rebooting..."). */
    reset_out();
    power_calls = 0;
    power_action = -1;
    shell_exec_line("reboot");
    assert(power_calls == 1 && "reboot must call the hook exactly once");
    assert(power_action == 1 && "reboot must pass action 1 (reset)");
    assert(strstr(out_buf, "rebooting") != NULL && "reboot must take the real branch");
    assert(strstr(out_buf, "no kernel power hook") == NULL && "reboot must not hit the fallback");
    printf("PASS: 'reboot' -> hook(1), real branch\n");

    printf("ALL SHELL-POWER TESTS PASS\n");
    return 0;
}
