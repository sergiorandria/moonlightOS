/* test_caps_bridge.c - differential bridge for MINT/GRANT.
 *
 * kernel/caps.h v2_mint/v2_grant vs a reference transcribed from the
 * Isabelle V2_D definitions (d_mint/d_grant/has_cap/cap_ok), restricted
 * to the model's rights domain {R,W}: C extensions (X for ELF code caps,
 * QX gate bit, junk bits) all fail in both by the domain/subset rules,
 * which the random rights masks exercise. Source caps in this test
 * carry only R/W rights, matching the model's cap_ok domain.
 */
#include <stdio.h>
#include <string.h>

#include "../kernel/caps.h"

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

/* Shadow state for the reference (tids 0..1, slots 0..7; ops use 0..4). */
typedef struct
{
    int valid;
    unsigned long obj;
    unsigned long rights; /* R/W bits only */
    int root;
} shadow_t;

static shadow_t shadow[2][8];
static v2_caps_t caps;

static int ref_has(int t, unsigned long s)
{
    shadow_t *c;
    if (t < 0 || t > 1 || s >= 8u)
        return 0;
    c = &shadow[t][s];
    return c->valid && c->obj < (unsigned long)V2_FRAMES_MAX && (c->rights & ~0x3UL) == 0;
}

static int ref_mint(int t, unsigned long src, unsigned long rights, unsigned long dst)
{
    shadow_t *c;
    if (!ref_has(t, src))
        return -1;
    c = &shadow[t][src];
    if ((rights & ~c->rights) != 0)
        return -1;
    if ((rights & ~0x3UL) != 0) /* rights subset of {crd, cwr} */
        return -1;
    if (dst >= (unsigned long)V2_CAP_SLOTS)
        return -1;
    if (dst < 8u && shadow[t][dst].valid)
        return -1;
    shadow[t][dst].valid = 1;
    shadow[t][dst].obj = c->obj;
    shadow[t][dst].rights = rights;
    shadow[t][dst].root = 0;
    return 0;
}

static int ref_grant(unsigned long from, unsigned long slot, int to, unsigned long dst)
{
    shadow_t *c;
    if (!ref_has((int)from, slot))
        return -1;
    if (to < 0 || to > 1)
        return -1;
    if (dst >= (unsigned long)V2_CAP_SLOTS)
        return -1;
    if (dst < 8u && shadow[to][dst].valid)
        return -1;
    c = &shadow[from][slot];
    shadow[to][dst].valid = 1;
    shadow[to][dst].obj = c->obj;
    shadow[to][dst].rights = c->rights;
    shadow[to][dst].root = 0;
    return 0;
}

static void check_slot(int t, unsigned long s, const char *why)
{
    v2_capslot_t *real = &caps.caps[t][s];
    shadow_t *ref = &shadow[t][s];
    if (s < 8u)
    {
        if ((int)real->valid != ref->valid || (ref->valid && (real->obj != ref->obj ||
                                                              real->rights != ref->rights ||
                                                              (int)real->root != ref->root)))
        {
            printf("FAIL: slot divergence %s t=%d s=%lu real(v=%d obj=%lu r=%lu root=%d) "
                   "ref(v=%d obj=%lu r=%lu root=%d)\n",
                   why, t, s, (int)real->valid, real->obj, real->rights, (int)real->root, ref->valid,
                   ref->obj, ref->rights, ref->root);
            failures++;
        }
    }
}

static void check_all(const char *why)
{
    int t;
    unsigned long s;
    for (t = 0; t < 2; t++)
        for (s = 0; s < 8u; s++)
            check_slot(t, s, why);
}

static unsigned long lcg_state = 0x2545f4914f6cdd1dUL;

static unsigned long lcg(void)
{
    lcg_state = lcg_state * 6364136223846793005UL + 1442695040888963407UL;
    return lcg_state >> 33;
}

int main(void)
{
    int iter, t;
    memset(&caps, 0, sizeof(caps));
    memset(shadow, 0, sizeof(shadow));
    v2_caps_init(&caps, 2);

    /* Seed shadow sources matching init roots for tids 0..1 slots 0..1:
     * v2_caps_init gives thread 0 roots; thread 1 starts empty. Mirror
     * by granting thread1 slot2 an RW cap obj 7 through the real ops and
     * the reference in lockstep below via initial manual installs. */
    for (t = 0; t < 2; t++)
    {
        unsigned long s;
        for (s = 0; s < 8u; s++)
        {
            shadow[t][s].valid = caps.caps[t][s].valid;
            shadow[t][s].obj = caps.caps[t][s].obj;
            shadow[t][s].rights = caps.caps[t][s].rights & 0x3UL;
            shadow[t][s].root = caps.caps[t][s].root;
        }
    }
    check_all("init");

    for (iter = 0; iter < 20000 && failures == 0; iter++)
    {
        unsigned long r = lcg();
        if ((r % 100u) < 50u)
        {
            int tt = (int)(lcg() % 2u);
            unsigned long src = lcg() % 5u;         /* incl. empty/OOB-ish */
            unsigned long rights = lcg() % 32u;     /* R/W/X/QX/junk bits */
            unsigned long dst = lcg() % 5u;
            int want = ref_mint(tt, src, rights, dst);
            int got = v2_mint(&caps, (unsigned long)tt, src, rights, dst);
            if ((want == 0) != (got == V2_OK))
            {
                printf("FAIL: mint iter=%d t=%d src=%lu rights=0x%lx dst=%lu ref=%d real=%d\n", iter,
                       tt, src, rights, dst, want, got);
                failures++;
                break;
            }
        }
        else
        {
            unsigned long from = lcg() % 2u;
            unsigned long slot = lcg() % 5u;
            int to = (int)(lcg() % 3u); /* 2 = out of live threads */
            unsigned long dst = lcg() % 5u;
            int want = ref_grant(from, slot, to, dst);
            int got = v2_grant(&caps, from, slot, (unsigned long)to, dst);
            if ((want == 0) != (got == V2_OK))
            {
                printf("FAIL: grant iter=%d from=%lu slot=%lu to=%d dst=%lu ref=%d real=%d\n", iter,
                       from, slot, to, dst, want, got);
                failures++;
                break;
            }
        }
        if ((iter & 63) == 0)
            check_all("random");
    }
    check_all("final");

    if (failures == 0)
        printf("PASS: test_caps_bridge\n");
    return failures != 0;
}
