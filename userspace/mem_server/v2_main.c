/* userspace/mem_server/v2_main.c - Stage 3 mem_server as a v2 userspace process.
 *
 * Freestanding rv64, V2 UABI only (ecalls 0..7, see kernel/kboot.c). Linked
 * at the frame-window base via userspace/v2_user.ld; entry is _v2_start
 * (userspace/lib/v2_start.S) which sets gp and calls mem_server_main.
 *
 * Boots from initrd: tools/mkinitrd.sh packs this ELF first (index 0) and
 * the kernel SPAWNs initrd index 0 into thread 2's VSpace at boot, jumping
 * to _v2_start in U-mode. The MEM-SRV banner below therefore proves
 * userspace execution from the initrd image (not the in-kernel stub).
 *
 * Service loop answers the boot liveness probe (MSG_PING -> MSG_PONG) and
 * rejects everything else. It deliberately does NOT forward allocation or
 * map requests: V2_INVOKE always acts on the *calling* thread (`cur`), so a
 * REQ_MAP from another thread would mutate this server's own VSpace, never
 * the requester's, and the old arms also skipped caller/ownership checks
 * (S6). Serving other threads' memory needs explicit capability transfer,
 * which this ABI does not expose; a wrong reply is worse than a clear -1.
 *
 * String literals are fine here (private rodata, U-mapped); stack buffers
 * live on our own private .ustack window (tid 2 @ 0x81002xxx, inside the
 * IPC data range) — the shared .udata stacks are gone (R1.1).
 * No globals: everything is stack-local so the image stays stateless.
 */
#include <stdint.h>

#include "services/ipc_protocol.h"

#define V2_PUTC 1
#define V2_PARK 2
#define V2_SEND 3
#define V2_RECV 4

#define RESP_ERR (-1L)

static long u_ecall3(long sys, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall"
                 : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2)
                 : "r"(r_a7)
                 : "memory");
    return r_a0;
}

static void u_putc(char c)
{
    u_ecall3(V2_PUTC, (long)(unsigned char)c, 0, 0);
}

static void u_puts(const char *s)
{
    while (*s)
        u_putc(*s++);
}

static long u_send(unsigned long ep, const uint64_t *p, unsigned long n)
{
    return u_ecall3(V2_SEND, (long)ep, (long)p, (long)n);
}

/* RECV returns words-written in a0, kernel-stamped sender in a1,
 * sender qube in a2, truncation flag in a3 (explicit, never silent). */
static long u_recv(unsigned long ep, uint64_t *buf, unsigned long cap,
                   unsigned long *sender, unsigned long *qube,
                   unsigned long *ovf)
{
    register long r_a0 asm("a0") = (long)ep;
    register long r_a1 asm("a1") = (long)buf;
    register long r_a2 asm("a2") = (long)cap;
    register long r_a3 asm("a3") = 0;
    register long r_a7 asm("a7") = V2_RECV;
    asm volatile("ecall"
                 : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3)
                 : "r"(r_a7)
                 : "memory");
    *sender = (unsigned long)r_a1;
    *qube = (unsigned long)r_a2;
    *ovf = (unsigned long)r_a3;
    return r_a0;
}

void mem_server_main(void)
{
    u_puts("MEM-SRV\n");

    /* Service loop: wait for requests, handle them, reply. Runs after the
     * A/B ping-pong has parked, so EPs 0-1 are quiet (no message stealing). */
    for (;;) {
        uint64_t buf[4];
        unsigned long snd = 0;
        unsigned long qb = 0;
        unsigned long ovf = 0;
        long n = u_recv(2, buf, 4, &snd, &qb, &ovf);
        long rc;

        /* Nothing to answer (recv failed): no valid sender exists. */
        if (n < 1)
            continue;

        /* Liveness probe (MSG_PING, services/ipc_protocol.h): reply one
         * pong word so the boot prober can prove this service runs and
         * serves IPC. Every other request is refused: see the header. */
        rc = ((long)buf[0] == (long)MSG_PING) ? (long)MSG_PONG : RESP_ERR;

        {
            uint64_t resp[1];
            resp[0] = (uint64_t)rc;
            u_send(snd, resp, 1);
        }
    }
}
