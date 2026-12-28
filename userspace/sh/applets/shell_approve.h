/*
 * shell_approve.h - operator verdicts for qrexec ASKs.
 *
 * AdminVM (tid 4) is the decider of record: it prints each ask with its
 * pinned hash and waits (tick-bounded) for a verdict on its endpoint.
 * The operator answers from this shell:
 *
 *     approve <idx> <hash>   /   deny <idx> <hash>
 *
 * The verdict [12, idx, approve, hash] goes to AdminVM EP4; AdminVM
 * validates idx+hash against the outstanding ask and forwards the
 * single T_DECIDE to the qrexec broker, which re-checks the pinned
 * hash before delivering. A wrong hash is dropped by AdminVM (and
 * would be dropped by the broker): no approval without the exact
 * hash the broker pinned at call time. Tag 12 must match T_VERDICT in
 * userspace/adminvm/v2_main_protocol.h.
 */
#ifndef SHELL_APPROVE_H
#define SHELL_APPROVE_H

#define SH_VERDICT_TAG 12u
#define SH_ADMIN_TID 4u

static inline int sh_parse_dec(const char *s, unsigned long *out)
{
    unsigned long v = 0;
    int digits = 0;
    if (!s || !*s)
        return -1;
    while (*s >= '0' && *s <= '9')
    {
        v = v * 10ul + (unsigned long)(*s++ - '0');
        digits = 1;
    }
    if (!digits || *s != '\0')
        return -1;
    *out = v;
    return 0;
}

static inline int sh_parse_hex64(const char *s, uint64_t *out)
{
    uint64_t v = 0;
    int digits = 0;
    if (!s || !*s)
        return -1;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        s += 2;
    if (!*s)
        return -1;
    while (*s)
    {
        unsigned d;
        if (*s >= '0' && *s <= '9')
            d = (unsigned)(*s - '0');
        else if (*s >= 'a' && *s <= 'f')
            d = (unsigned)(*s - 'a' + 10);
        else if (*s >= 'A' && *s <= 'F')
            d = (unsigned)(*s - 'A' + 10);
        else
            return -1;
        v = (v << 4) | (uint64_t)d;
        digits = 1;
        s++;
    }
    if (!digits)
        return -1;
    *out = v;
    return 0;
}

static inline int cmd_decide_verdict(int argc, char **argv, int approve)
{
    unsigned long idx;
    uint64_t hash;
    moonlight_msg_t m = {0};

    if (argc < 3 || sh_parse_dec(argv[1], &idx) != 0 ||
        sh_parse_hex64(argv[2], &hash) != 0)
    {
        sh_puts(approve ? "usage: approve <idx> <hash>\n"
                        : "usage: deny <idx> <hash>\n");
        return 1;
    }
    m.length = 4;
    m.words[0] = SH_VERDICT_TAG;
    m.words[1] = (uint64_t)idx;
    m.words[2] = approve ? 1u : 0u;
    m.words[3] = hash;
    if (sh_net_send(SH_ADMIN_TID, &m) < 0)
    {
        sh_puts("decide: AdminVM unreachable\n");
        return 1;
    }
    sh_puts(approve ? "approve: verdict sent for idx " : "deny: verdict sent for idx ");
    sh_print_ulong(idx);
    sh_putc('\n');
    return 0;
}

static inline int cmd_approve(int argc, char **argv)
{
    return cmd_decide_verdict(argc, argv, 1);
}

static inline int cmd_deny(int argc, char **argv)
{
    return cmd_decide_verdict(argc, argv, 0);
}

#endif /* SHELL_APPROVE_H */
