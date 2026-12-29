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
#include "services/v2_uabi.h" /* syscall numbers + ecall stubs, shared */

#define RESP_ERR (-1L)

void mem_server_main(void)
{
    /* Twice, yield-separated: per-byte PUTC lines interleave with other
     * serial writers at boot (same corruption class as the LIVE markers),
     * and one copy can land corrupted mid-line ("MEM-SQREXEC: up"). */
    u_puts("MEM-SRV\n");
    (void)u_yield();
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
