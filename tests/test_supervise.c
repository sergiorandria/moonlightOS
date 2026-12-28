/* test_supervise.c - respawn policy (kernel/supervise.h): the stateless
 * boot services plus cryptblk (9) are eligible - cryptblk's boot handoff
 * re-requests the vault-cached boot seed, so a respawn re-derives the
 * same keys. Vault (8) still refuses: its cache/KEK state dies with it.
 * Budget bounded, key-holder/unregistered never respawn. */
#include <stdio.h>

#include "../kernel/supervise.h"

static int failures;

#define CHECK(cond, why)                                                                           \
    do                                                                                             \
    {                                                                                              \
        if (!(cond))                                                                               \
        {                                                                                          \
            printf("FAIL: %s (line %d)\n", why, __LINE__);                                         \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

int main(void)
{
    static const unsigned eligible[] = {2u, 6u, 9u, 10u, 20u, 21u};
    static const unsigned excluded[] = {0u, 1u, 3u, 4u, 5u, 7u, 8u, 11u, 19u, 22u, 23u, 1000u};
    unsigned i;

    for (i = 0; i < sizeof(eligible) / sizeof(eligible[0]); i++)
        CHECK(v2_respawn_eligible(eligible[i]), "stateless service eligible");
    for (i = 0; i < sizeof(excluded) / sizeof(excluded[0]); i++)
        CHECK(!v2_respawn_eligible(excluded[i]), "non-service / key-holder excluded");

    /* Registration grants exactly V2_RESPAWN_BUDGET attempts. */
    {
        v2_respawn_state_t st = {0, 0};
        unsigned left;
        CHECK(v2_respawn_register(&st, 6u) == 1, "net registers");
        CHECK(st.registered == 1 && st.budget == V2_RESPAWN_BUDGET, "fresh budget");
        for (left = 0; left < V2_RESPAWN_BUDGET; left++)
            CHECK(v2_respawn_consume(&st, 6u) == 1, "consume within budget");
        CHECK(v2_respawn_consume(&st, 6u) == 0, "exhausted budget refuses");
        CHECK(st.budget == 0, "budget never underflows");
    }

    /* Unregistered and ineligible tids never respawn, even with budget. */
    {
        v2_respawn_state_t st = {0, 0};
        CHECK(v2_respawn_consume(&st, 6u) == 0, "unregistered refuses");
        CHECK(v2_respawn_register(&st, 8u) == 0, "vault refuses registration");
        CHECK(st.registered == 0, "vault stays unregistered");
        CHECK(v2_respawn_consume(&st, 8u) == 0, "vault never respawns");
        CHECK(v2_respawn_register(&st, 9u) == 1, "cryptblk registers (seed reissue)");
        CHECK(v2_respawn_register(NULL, 6u) == 0, "null state refuses");
        CHECK(v2_respawn_consume(NULL, 6u) == 0, "null consume refuses");
    }

    /* Re-registration (a fresh boot spawn) refills the budget. */
    {
        v2_respawn_state_t st = {0, 0};
        CHECK(v2_respawn_register(&st, 10u) == 1, "gui registers");
        CHECK(v2_respawn_consume(&st, 10u) == 1, "gui consume 1");
        CHECK(v2_respawn_consume(&st, 10u) == 1, "gui consume 2");
        CHECK(v2_respawn_register(&st, 10u) == 1, "gui re-registers");
        CHECK(st.budget == V2_RESPAWN_BUDGET, "budget refilled on re-register");
    }

    if (failures == 0)
        printf("PASS: test_supervise\n");
    return failures != 0;
}
