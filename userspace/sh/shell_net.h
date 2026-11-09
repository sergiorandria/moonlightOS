/*
 * shell_net.h - network applets: `net` and `ping`
 *
 * The NIC is owned by the net compartment (tid 6, endpoint 6). The shell has
 * no device access, so both applets are thin clients of its RPC:
 *
 *   S_STATUS [18, 0, 0, 0]        -> [S_OK, ip, gw, dns] / [S_ERR, 0,0,0]
 *   S_PING   [19, ip, seq, 0]     -> [S_OK, rtt_ms, 0, 0] / [S_ERR, code, 0,0]
 *
 * The server answers S_STATUS straight from its live address state (the DHCP
 * lease when one was obtained) and runs the echo itself for S_PING: it builds
 * the frame, resolves the next hop and pumps its own RX ring, because a client
 * compartment cannot touch the virtio queues.
 *
 * Reply matching is on the kernel-stamped sender, exactly like shell_disk.h:
 * replies from other services sharing the shell's endpoint are skipped, never
 * mistaken for ours. On the host (unit tests include shell_core.h without
 * lib/moonlight.c) the transport seam fails closed and the applets report the
 * service as unavailable.
 */

#ifndef SHELL_NET_H
#define SHELL_NET_H

#include "../lib/moonlight.h"

#define SH_NET_TID 6 /* net service thread */
#define SH_NET_EP 1  /* our own endpoint: the shell's tid */

#define SH_NET_S_OK 12
#define SH_NET_S_ERR 15
#define SH_NET_S_STATUS 18
#define SH_NET_S_PING 19

/* Last transport/service failure code (0 when the last call succeeded). */
static int sh_net_rc;

#if defined(__riscv)
static inline int sh_net_send(uint32_t ep, void *m) { return moonlight_send(ep, m); }
static inline int sh_net_recv(uint32_t ep, void *m) { return moonlight_recv(ep, m); }
#else
static inline int sh_net_send(uint32_t ep, void *m)
{
    (void)ep;
    (void)m;
    return -1;
}
static inline int sh_net_recv(uint32_t ep, void *m)
{
    (void)ep;
    (void)m;
    return -1;
}
#endif

/* One request/reply round trip. `tag` plus up to two argument words go out;
 * up to three reply words come back (unused outputs may be NULL). Returns 0
 * on S_OK, -1 otherwise with the reason in sh_net_rc: a negative transport
 * code, or the server's own error word (1 no route, 2 build/send failure,
 * 3 timeout for S_PING; 0 for S_STATUS with no address state). */
static int sh_net_call(uint64_t tag, uint64_t a, uint64_t b, uint64_t *o0, uint64_t *o1, uint64_t *o2)
{
    moonlight_msg_t m;
    moonlight_msg_t r;
    unsigned long spins;
    int rc;

    m = (moonlight_msg_t){0};
    m.length = 4;
    m.words[0] = tag;
    m.words[1] = a;
    m.words[2] = b;
    m.words[3] = 0;
    rc = sh_net_send(SH_NET_TID, &m);
    if (rc < 0)
    {
        sh_net_rc = rc;
        return -1;
    }
    for (spins = 0; spins < 4096UL; spins++) /* bound: 4096 */
    {
        rc = sh_net_recv(SH_NET_EP, &r);
        if (rc < 0)
        {
            sh_net_rc = rc;
            return -1;
        }
        if (r.sender_tcb != SH_NET_TID)
            continue; /* another service's traffic on our endpoint */
        if (r.length < 1)
        {
            sh_net_rc = -100;
            return -1;
        }
        if (r.words[0] == SH_NET_S_OK)
        {
            if (o0 && r.length > 1)
                *o0 = r.words[1];
            if (o1 && r.length > 2)
                *o1 = r.words[2];
            if (o2 && r.length > 3)
                *o2 = r.words[3];
            sh_net_rc = 0;
            return 0;
        }
        if (r.words[0] == SH_NET_S_ERR)
        {
            sh_net_rc = r.length > 1 ? (int)r.words[1] : -101;
            return -1;
        }
        /* Unknown reply shape: keep scanning for ours. */
    }
    sh_net_rc = -102; /* only foreign replies within the bound */
    return -1;
}

static void sh_net_put_ip(uint32_t ip)
{
    sh_print_ulong((unsigned long)((ip >> 24) & 0xFFu));
    sh_putc('.');
    sh_print_ulong((unsigned long)((ip >> 16) & 0xFFu));
    sh_putc('.');
    sh_print_ulong((unsigned long)((ip >> 8) & 0xFFu));
    sh_putc('.');
    sh_print_ulong((unsigned long)(ip & 0xFFu));
}

/* Dotted-quad parser: exactly four 0..255 parts, no sign, no trailing junk. */
static int sh_net_parse_ip(const char *s, uint32_t *out)
{
    uint32_t v = 0;
    int part;

    if (!s || !out)
        return -1;
    for (part = 0; part < 4; part++) /* bound: 4 */
    {
        unsigned long n = 0;
        int digits = 0;
        while (*s >= '0' && *s <= '9') /* bound: short arg string */
        {
            n = n * 10UL + (unsigned long)(*s - '0');
            if (n > 255UL)
                return -1;
            s++;
            digits++;
        }
        if (!digits)
            return -1;
        v = (v << 8) | (uint32_t)n;
        if (part < 3)
        {
            if (*s != '.')
                return -1;
            s++;
        }
    }
    if (*s != '\0')
        return -1;
    *out = v;
    return 0;
}

/* `net`: address state as the net service sees it (the DHCP lease when one
 * was obtained, else the built-in SLIRP defaults). */
static int cmd_net(int argc, char **argv)
{
    uint64_t ip = 0, gw = 0, dns = 0;

    (void)argc;
    (void)argv;
    if (sh_net_call(SH_NET_S_STATUS, 0, 0, &ip, &gw, &dns) != 0)
    {
        sh_puts("net: network service unavailable (rc=");
        sh_print_ulong((unsigned long)(unsigned int)sh_net_rc);
        sh_puts(")\n");
        return 1;
    }
    sh_puts("net: ip ");
    sh_net_put_ip((uint32_t)ip);
    sh_puts("  gw ");
    sh_net_put_ip((uint32_t)gw);
    sh_puts("  dns ");
    sh_net_put_ip((uint32_t)dns);
    sh_putc('\n');
    return 0;
}

/* `ping <a.b.c.d>`: one ICMP echo round-trip, executed by the NIC owner. */
static int cmd_ping(int argc, char **argv)
{
    uint32_t ip = 0;
    uint64_t ms = 0;

    if (argc < 2)
    {
        sh_puts("ping: usage: ping <a.b.c.d>\n");
        return 2;
    }
    if (sh_net_parse_ip(argv[1], &ip) != 0)
    {
        sh_puts("ping: bad address: ");
        sh_puts(argv[1]);
        sh_putc('\n');
        return 2;
    }
    if (sh_net_call(SH_NET_S_PING, (uint64_t)ip, 1, &ms, 0, 0) != 0)
    {
        sh_puts("ping: ");
        sh_net_put_ip(ip);
        sh_puts(": no reply");
        switch (sh_net_rc)
        {
        case 1:
            sh_puts(" (no route: gateway not resolved)");
            break;
        case 2:
            sh_puts(" (send failed)");
            break;
        case 3:
            sh_puts(" (timeout)");
            break;
        default:
            sh_puts(" (service unavailable, rc=");
            sh_print_ulong((unsigned long)(unsigned int)sh_net_rc);
            sh_putc(')');
            break;
        }
        sh_putc('\n');
        return 1;
    }
    sh_puts("ping: ");
    sh_net_put_ip(ip);
    sh_puts(" seq=1 time=");
    sh_print_ulong((unsigned long)ms);
    sh_puts("ms\n");
    return 0;
}

#endif /* SHELL_NET_H */
