/* tests/test_power_sbi.c - KAT for the machine-lifecycle pure model
 * (kernel/power.h): the V2_POWER action catalog and the SBI System Reset
 * Extension (SRST) encoding the kernel TU (kernel/power.c) issues from
 * S-mode (OpenSBI serves M-mode). Host-only: no MMIO, no ecall.
 *
 * A drift here is dangerous, not cosmetic: a "reboot" encoded as a
 * shutdown would halt the box, and a bad action that still issued the
 * ecall could reset the machine. The helpers exercised here
 * (v2_power_action_ok / v2_power_srst_args) are the SAME ones sys_power()
 * consumes, so this is the real policy, not a parallel copy.
 *
 * Run: gcc -Wall -Wextra -Werror -o /tmp/test_power_sbi \
 *          tests/test_power_sbi.c && /tmp/test_power_sbi
 */
#include <stdio.h>

#include "../kernel/power.h"

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL: %s (line %d)\n", #c, __LINE__);                                                              \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

static int test_catalog(void)
{
    /* The two live actions. */
    CHECK(v2_power_action_ok(V2_POWER_OFF));
    CHECK(v2_power_action_ok(V2_POWER_REBOOT));
    /* Anything else is rejected, fail closed. The sign-extended -1 case is
     * the one a sloppy range check would miss. */
    CHECK(!v2_power_action_ok(2));
    CHECK(!v2_power_action_ok((uint64_t)-1));
    CHECK(!v2_power_action_ok(0x100000000UL));
    printf("PASS: action catalog\n");
    return 0;
}

static int test_encoding(void)
{
    uint64_t rt;

    rt = 0xDEADBEEFUL;
    CHECK(v2_power_srst_args(V2_POWER_OFF, &rt) == 1);
    CHECK(rt == V2_SBI_RESET_TYPE_SHUTDOWN);
    CHECK(rt != V2_SBI_RESET_TYPE_COLD_REBOOT);

    rt = 0xDEADBEEFUL;
    CHECK(v2_power_srst_args(V2_POWER_REBOOT, &rt) == 1);
    CHECK(rt == V2_SBI_RESET_TYPE_COLD_REBOOT);
    CHECK(rt != V2_SBI_RESET_TYPE_SHUTDOWN);

    /* Bad action: no ecall, and the out param is left untouched. */
    rt = 0xDEADBEEFUL;
    CHECK(v2_power_srst_args(2, &rt) == 0);
    CHECK(rt == 0xDEADBEEFUL);

    /* NULL out: fail closed, never dereference. */
    CHECK(v2_power_srst_args(V2_POWER_OFF, 0) == 0);
    printf("PASS: SRST reset-type encoding\n");
    return 0;
}

static int test_srst_ids(void)
{
    /* The EID spells "SRST" big-endian; a typo would make the ecall miss the
     * extension entirely (and OpenSBI would return NOT_SUPPORTED). */
    CHECK(V2_SBI_EXT_SRST == 0x53525354UL);
    CHECK(V2_SBI_SRST_FID_SYSTEM_RESET == 0);
    CHECK(V2_SBI_RESET_REASON_NONE == 0);
    printf("PASS: SRST EID/FID/reason pinned\n");
    return 0;
}

int main(void)
{
    printf("=== power (machine lifecycle) tests ===\n");
    if (test_catalog() || test_encoding() || test_srst_ids())
        return 1;
    printf("ALL POWER-SBI TESTS PASS\n");
    return 0;
}
