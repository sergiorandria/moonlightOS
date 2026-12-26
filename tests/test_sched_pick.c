/* test_sched_pick.c - differential bridge for the scheduler decision.
 *
 * v2_sched_pick (kernel/sched_pick.h, the offset loop sched.c runs) vs an
 * independent reference transcribed from the Isabelle V2_A definitions:
 * sched_pick = Min{Runnable i > cur} if any, else Min{Runnable i}.
 * Exhaustive for n <= 5 (all runnable masks x cur), randomized n = 20.
 * V2_A.thy also checks the offset form exhaustively for lengths <= 4
 * (pick_rot_agrees, by eval): the two sides meet in the middle.
 */
#include <stdio.h>

#include "../kernel/sched_pick.h"

static int failures;

/* Set-semantics reference, deliberately structured unlike the offset
 * loop: two linear scans (after-set, then overall minimum). */
static int ref_pick(const unsigned char *r, int n, int cur)
{
    int i;
    if (!r || n <= 0 || cur < 0 || cur >= n)
        return -1;
    for (i = cur + 1; i < n; i++)
        if (r[i])
            return i;
    for (i = 0; i < n; i++)
        if (r[i])
            return i;
    return -1;
}

static void check(const unsigned char *r, int n, int cur, const char *why)
{
    int got = v2_sched_pick(r, n, cur);
    int want = ref_pick(r, n, cur);
    if (got != want)
    {
        printf("FAIL: %s n=%d cur=%d got=%d want=%d\n", why, n, cur, got, want);
        failures++;
    }
}

int main(void)
{
    unsigned char r[32];
    int n, cur, mask, i;

    /* Exhaustive small n: every runnable mask x every cur. */
    for (n = 1; n <= 5; n++)
    {
        int total = 1 << n;
        for (mask = 0; mask < total; mask++)
        {
            for (i = 0; i < n; i++)
                r[i] = (mask >> i) & 1u;
            for (cur = 0; cur < n; cur++)
                check(r, n, cur, "exhaustive");
        }
    }

    /* Randomized n = 20 (fixed seed LCG, deterministic gate). */
    {
        unsigned long seed = 0x5eed1234UL;
        int iter;
        for (iter = 0; iter < 100000; iter++)
        {
            seed = seed * 6364136223846793005UL + 1442695040888963407UL;
            n = 1 + (int)((seed >> 33) % 20u);
            for (i = 0; i < n; i++)
            {
                seed = seed * 6364136223846793005UL + 1442695040888963407UL;
                r[i] = (unsigned char)((seed >> 61) & 1u);
            }
            seed = seed * 6364136223846793005UL + 1442695040888963407UL;
            cur = (int)((seed >> 33) % (unsigned long)n);
            check(r, n, cur, "random20");
            if (failures > 5)
                break;
        }
    }

    /* Edges: invalid inputs fail closed; self-only runnable wraps to cur. */
    check(NULL, 4, 0, "null");
    {
        unsigned char one[] = {0, 1, 0};
        if (v2_sched_pick(one, 0, 0) != -1 || v2_sched_pick(one, 3, -1) != -1 ||
            v2_sched_pick(one, 3, 3) != -1)
        {
            printf("FAIL: invalid args must return -1\n");
            failures++;
        }
        if (v2_sched_pick(one, 3, 1) != 1)
        {
            printf("FAIL: sole runnable must wrap to itself\n");
            failures++;
        }
    }

    if (failures == 0)
        printf("PASS: test_sched_pick\n");
    return failures != 0;
}
