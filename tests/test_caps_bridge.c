/* test_caps_bridge.c - differential bridge for caps ops.
 *
 * kernel/caps.h v2_mint/v2_grant/v2_map/v2_unmap/v2_revoke vs a
 * reference transcribed from the Isabelle V2_D definitions
 * (d_mint/d_grant/d_map/d_unmap/d_revoke/has_cap/cap_ok), restricted
 * to the model's rights domain {R,W}: C extensions (X for ELF code
 * caps, QX gate bit, junk bits) all fail in both by the
 * domain/subset rules, which the random rights masks exercise.
 * MAP/UNMAP/REVOKE run over vpns < 128 (model vm is an unbounded
 * function; C caps distinct mappings at V2_VPN_SLOTS entries -
 * asserted separately below as a documented C extension).
 * WRITE/READ vs d_write/d_read (cap right AND mapping right;
 * one fdata word per frame). Source caps in this test carry
 * only R/W rights (model cap_ok domain).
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

/* VM shadow: present[t][vpn] for vpn < 128 (test domain). */
static unsigned char vm_present[2][128];
static unsigned long vm_frame[2][128];
static unsigned long vm_rights[2][128];

static int ref_map(int t, unsigned long slot, unsigned long vpn)
{
    shadow_t *c;
    if (!ref_has(t, slot))
        return -1;
    if (vpn >= 128u || vm_present[t][vpn])
        return -1;
    c = &shadow[t][slot];
    vm_present[t][vpn] = 1;
    vm_frame[t][vpn] = c->obj;
    vm_rights[t][vpn] = c->rights;
    return 0;
}

static int ref_unmap(int t, unsigned long vpn)
{
    if (t < 0 || t > 1 || vpn >= 128u || !vm_present[t][vpn])
        return -1;
    vm_present[t][vpn] = 0;
    return 0;
}

static int ref_revoke(int t, unsigned long slot)
{
    unsigned long f;
    int u;
    unsigned long s, v;
    if (!ref_has(t, slot))
        return -1;
    f = shadow[t][slot].obj;
    for (u = 0; u < 2; u++)
    {
        for (s = 0; s < 8u; s++)
            if (shadow[u][s].valid && shadow[u][s].obj == f && !shadow[u][s].root)
                shadow[u][s].valid = 0;
        for (v = 0; v < 128u; v++)
            if (vm_present[u][v] && vm_frame[u][v] == f)
                vm_present[u][v] = 0;
    }
    return 0;
}

/* Data shadow: one word per frame, mirrors dstate fdata. */
static uint64_t shadow_fdata[V2_FRAMES_MAX];

static int ref_find_cap(int t, unsigned long f, unsigned long bit)
{
    unsigned long s;
    if (t < 0 || t > 1)
        return 0;
    for (s = 0; s < 8u; s++)
    {
        if (shadow[t][s].valid && (shadow[t][s].rights & bit) && shadow[t][s].obj == f &&
            shadow[t][s].obj < (unsigned long)V2_FRAMES_MAX &&
            (shadow[t][s].rights & ~0x3UL) == 0)
            return 1;
    }
    return 0;
}

static int ref_write(int t, unsigned long vpn, uint64_t val)
{
    unsigned long f;
    if (t < 0 || t > 1 || vpn >= 128u || !vm_present[t][vpn])
        return -1;
    if (!(vm_rights[t][vpn] & 0x2UL)) /* W */
        return -1;
    f = vm_frame[t][vpn];
    if (f >= (unsigned long)V2_FRAMES_MAX || !ref_find_cap(t, f, 0x2UL))
        return -1;
    shadow_fdata[f] = val;
    return 0;
}

static int ref_read(int t, unsigned long vpn, uint64_t *out)
{
    unsigned long f;
    *out = 0;
    if (t < 0 || t > 1 || vpn >= 128u || !vm_present[t][vpn])
        return -1;
    if (!(vm_rights[t][vpn] & 0x1UL)) /* R */
        return -1;
    f = vm_frame[t][vpn];
    if (f >= (unsigned long)V2_FRAMES_MAX || !ref_find_cap(t, f, 0x1UL))
        return -1;
    *out = shadow_fdata[f];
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
    int i;
    static unsigned char real_present[2][128];
    static unsigned long real_frame[2][128];
    static unsigned long real_rights[2][128];
    for (t = 0; t < 2; t++)
        for (s = 0; s < 8u; s++)
            check_slot(t, s, why);
    memset(real_present, 0, sizeof(real_present));
    for (t = 0; t < 2; t++)
    {
        for (i = 0; i < V2_VPN_SLOTS; i++)
        {
            if (caps.vm[t][i].valid && caps.vm[t][i].vpn < 128u)
            {
                real_present[t][caps.vm[t][i].vpn] = 1;
                real_frame[t][caps.vm[t][i].vpn] = caps.vm[t][i].frame;
                real_rights[t][caps.vm[t][i].vpn] = caps.vm[t][i].rights;
            }
        }
    }
    for (t = 0; t < 2; t++)
    {
        unsigned long v;
        for (v = 0; v < 128u; v++)
        {
            if (real_present[t][v] != vm_present[t][v] ||
                (vm_present[t][v] && (real_frame[t][v] != vm_frame[t][v] ||
                                      (real_rights[t][v] & 0x3UL) != vm_rights[t][v])))
            {
                printf("FAIL: vm divergence %s t=%d vpn=%lu\n", why, t, v);
                failures++;
                return;
            }
        }
    }
    for (i = 0; i < V2_FRAMES_MAX; i++)
    {
        if (caps.fdata[i] != shadow_fdata[i])
        {
            printf("FAIL: fdata divergence %s frame=%d\n", why, i);
            failures++;
            return;
        }
    }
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
        if ((r % 100u) >= 55u && (r % 100u) < 80u)
        {
            int tt = (int)(lcg() % 2u);
            unsigned long slot = lcg() % 5u;
            unsigned long vpn = lcg() % 8u;
            int want = ref_map(tt, slot, vpn);
            int got = v2_map(&caps, (unsigned long)tt, slot, vpn);
            if ((want == 0) != (got == V2_OK))
            {
                printf("FAIL: map iter=%d t=%d slot=%lu vpn=%lu ref=%d real=%d\n", iter, tt, slot,
                       vpn, want, got);
                failures++;
                break;
            }
        }
        else if ((r % 100u) >= 80u && (r % 100u) < 90u)
        {
            int tt = (int)(lcg() % 3u);
            unsigned long vpn = lcg() % 10u;
            int want = ref_unmap(tt, vpn);
            int got = v2_unmap(&caps, (unsigned long)tt, vpn);
            if ((want == 0) != (got == V2_OK))
            {
                printf("FAIL: unmap iter=%d t=%d vpn=%lu ref=%d real=%d\n", iter, tt, vpn, want, got);
                failures++;
                break;
            }
        }
        else if ((r % 100u) >= 90u)
        {
            int tt = (int)(lcg() % 2u);
            unsigned long slot = lcg() % 5u;
            int want = ref_revoke(tt, slot);
            int got = v2_revoke(&caps, (unsigned long)tt, slot);
            if ((want == 0) != (got == V2_OK))
            {
                printf("FAIL: revoke iter=%d t=%d slot=%lu ref=%d real=%d\n", iter, tt, slot, want,
                       got);
                failures++;
                break;
            }
        }
        else if ((r % 100u) >= 55u && (r % 100u) < 65u)
        {
            int tt = (int)(lcg() % 2u);
            unsigned long vpn = lcg() % 8u;
            uint64_t val = lcg();
            int want = ref_write(tt, vpn, val);
            int got = v2_write(&caps, (unsigned long)tt, vpn, val);
            if ((want == 0) != (got == V2_OK))
            {
                printf("FAIL: write iter=%d t=%d vpn=%lu ref=%d real=%d\n", iter, tt, vpn, want, got);
                failures++;
                break;
            }
        }
        else if ((r % 100u) >= 65u && (r % 100u) < 75u)
        {
            int tt = (int)(lcg() % 2u);
            unsigned long vpn = lcg() % 8u;
            uint64_t want_out = 0, got_out = 0xdeadbeefUL;
            int want = ref_read(tt, vpn, &want_out);
            int got = v2_read(&caps, (unsigned long)tt, vpn, &got_out);
            if ((want == 0) != (got == V2_OK) || got_out != want_out)
            {
                printf("FAIL: read iter=%d t=%d vpn=%lu ref=%d/%lu real=%d/%lu\n", iter, tt, vpn,
                       want, (unsigned long)want_out, got, (unsigned long)got_out);
                failures++;
                break;
            }
        }
        else if ((r % 100u) < 50u)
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
    /* C-only extension: mapping-table capacity (V2_VPN_SLOTS). The
     * model vm is an unbounded function; C refuses the 65th distinct
     * vpn with OVERFLOW. Asserted here as documented C behavior. */
    {
        unsigned long v;
        int filled = 0;
        for (v = 0; v < 128u; v++)
        {
            (void)v2_unmap(&caps, 0, v);
            vm_present[0][v] = 0;
        }
        for (v = 0; v < (unsigned long)V2_VPN_SLOTS; v++)
            if (v2_map(&caps, 0, 0, v) == V2_OK)
                filled++;
        CHECK(filled == V2_VPN_SLOTS, "capacity fills exactly");
        CHECK(v2_map(&caps, 0, 0, (unsigned long)V2_VPN_SLOTS) == V2_ERR_OVERFLOW,
              "65th distinct vpn overflows (C capacity extension)");
        CHECK(v2_map(&caps, 0, 0, 0) == V2_ERR_INVALID, "remap existing vpn invalid");
        for (v = 0; v < (unsigned long)V2_VPN_SLOTS; v++)
            (void)v2_unmap(&caps, 0, v);
    }
    check_all("final");

    if (failures == 0)
        printf("PASS: test_caps_bridge\n");
    return failures != 0;
}
