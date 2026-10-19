/* v2 U-mode threads (Stage 2). Freestanding, linked into .utext/.ustack.
 * CONSTRAINT (Stage-1, documented): no string literals, no globals here.
 * Literals would land in kernel .rodata (U=0, fault on U access) and gp
 * points at the kernel small-data area. Everything below is immediates +
 * stack locals, so code runs with any gp. Stage 3 (ELF loader) lifts this
 * with per-process gp + private rodata.
 *
 * Demo (mirrors V2_C ipc_demo_ping/pong/notify): A SENDs ping, B RECVs
 * and prints it, B NOTIFYs A then SENDs pong, A RECVs, prints, WAITs
 * (takes the earlier notify), both park. Message bytes travel only via
 * the kernel endpoint (copy IN + copy OUT). Each thread runs on its own
 * private stack window (R1.1, one window per tid at UBASE_STACK) and no
 * shared U-mode-WRITABLE stack or data page is mapped: the old .udata
 * megapage is gone. Two shared mappings remain, neither U-mode-writable
 * data: (a) the kernel image (l0_k) is mapped into every VSpace but is
 * S-only (PTE_U clear), so U-mode cannot reach it; (b) the virtio
 * transport pages (VIRTIO0_BASE) are the SAME physical pages mapped into
 * more than one service thread (tid 6 net + tid 8 vault at the same UVA
 * 0x80A00000, plus tid 9/tid 10 at their own UVAs) — genuine residual
 * U-mode sharing, which R1.2 / Task 1.2 removes. .utext is RX. */
#include <stdint.h>

#include "stack_layout.h" /* vm_ustack_register: R1.1 private stacks */

#define V2_YIELD 0
#define V2_PUTC 1
#define V2_PARK 2
#define V2_SEND 3
#define V2_RECV 4
#define V2_NOTIFY 5
#define V2_WAIT 6
#define V2_INVOKE 7

/* mem_server IPC protocol */
#define REQ_ALLOC 1
#define REQ_MAP 2
#define REQ_UNMAP 3
#define RESP_ERR -1

/* S4a GUI color constants (XRGB 32-bit format) */
#define COLOR_BLACK 0x00000000UL
#define COLOR_RED 0x00FF0000UL
#define COLOR_GREEN 0x0000FF00UL
#define COLOR_BLUE 0x000000FFUL

/* V2_INVOKE sub-operations (must match kernel kboot.c) */
#define V2_INV_PT_ALLOC 6
#define V2_INV_ELF_CHECK 7
#define V2_INV_ELF_MAP 8
#define V2_INV_SPAWN 9
#define V2_INV_FORK 10
#define V2_INV_EXEC 11
#define V2_INV_WRITE 12
#define V2_INV_READ 13

#define V2_INV_MAP 3
#define V2_INV_UNMAP 4
#define V2_INV_REVOKE 5

static long u_ecall3(long sys, long a0, long a1, long a2)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2) : "r"(r_a7) : "memory");
    return r_a0;
}

static long u_ecall4(long sys, long a0, long a1, long a2, long a3)
{
    register long r_a0 asm("a0") = a0;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = sys;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3) : "r"(r_a7) : "memory");
    return r_a0;
}

static void uputc(char c)
{
    u_ecall3(V2_PUTC, (long)(unsigned char)c, 0, 0);
}

static void upark(void)
{
    u_ecall3(V2_PARK, 0, 0, 0);
    for (;;)
        u_ecall3(V2_YIELD, 0, 0, 0); /* unreachable: park never returns */
}

static long usend(unsigned long ep, const uint64_t *p, unsigned long n)
{
    return u_ecall3(V2_SEND, (long)ep, (long)p, (long)n);
}

/* RECV returns words-written in a0, kernel-stamped sender in a1,
 * sender qube in a2, truncation flag in a3 (explicit, never silent). */
static long urecv(unsigned long ep, uint64_t *buf, unsigned long cap, unsigned long *sender, unsigned long *qube,
                  unsigned long *ovf)
{
    register long r_a0 asm("a0") = (long)ep;
    register long r_a1 asm("a1") = (long)buf;
    register long r_a2 asm("a2") = (long)cap;
    register long r_a3 asm("a3") = 0;
    register long r_a7 asm("a7") = V2_RECV;
    asm volatile("ecall" : "+r"(r_a0), "+r"(r_a1), "+r"(r_a2), "+r"(r_a3) : "r"(r_a7) : "memory");
    *sender = (unsigned long)r_a1;
    *qube = (unsigned long)r_a2;
    *ovf = (unsigned long)r_a3;
    return r_a0;
}

static long unotify(unsigned long t, unsigned long bits)
{
    return u_ecall3(V2_NOTIFY, (long)t, (long)bits, 0);
}

static long uwait(void)
{
    return u_ecall3(V2_WAIT, 0, 0, 0);
}

/* Single invoke path: all four args forwarded (a3 reaches the kernel;
 * MINT/GRANT/ELF_CHECK-style dst args are no longer dropped). */
static long u_invoke(long op, long a1, long a2, long a3)
{
    return u_ecall4(V2_INVOKE, op, a1, a2, a3);
}

/* Print low bytes of w[0..n): immediates only, no literals. */
static void uputs_n(const uint64_t *w, long n)
{
    for (long i = 0; i < n; i++)
        uputc((char)(w[i] & 0xFF));
    uputc('\n');
}

/* Decimal print (immediates only, no literals). */
__attribute__((section(".utext"), noinline)) static void uputdec(long v)
{
    if (v < 0)
    {
        uputc('-');
        v = -v;
    }
    if (v >= 10)
        uputdec(v / 10);
    uputc((char)('0' + (v % 10)));
}

/* Thread A: ping -> recv pong -> wait notify -> park. */
__attribute__((section(".utext"), noinline)) void user_a_main(void)
{
    uint64_t ping[2];
    uint64_t out[4];
    unsigned long snd;
    unsigned long qb;
    unsigned long ovf;
    long n;
    long bits;
    ping[0] = 'p';
    ping[1] = 'n';
    uputc('A');
    uputc('\n');
    usend(1, ping, 2);
    n = urecv(0, out, 4, &snd, &qb, &ovf);
    uputc('A');
    uputc((char)('0' + snd)); /* kernel-stamped sender: must be 1 */
    uputc((char)('0' + ovf)); /* must be 0: pong fits */
    uputs_n(out, n);
    bits = uwait(); /* takes B's earlier notify */
    uputc('W');
    uputc((char)('0' + bits)); /* must be 1 */
    uputc('\n');
    /* Live qrexec legs (deferred-A): wait for the admin handshake
     * (ADMIN_LIVE_BIT 2), then drive ask + deny over EP3 as
     * SEND + RECV call/response pairs. */
    bits = uwait();
    if (bits != 2)
        upark();
    {
        uint64_t call[4];
        uint64_t rep[4];
        unsigned long s = 0, q = 0, o = 0;
        long n;
        call[0] = 1; /* T_CALL */
        call[1] = 1; /* keys.sign */
        call[2] = 0;
        call[3] = 0;
        if (usend(3, call, 4) != 0)
            upark();
        n = urecv(0, rep, 4, &s, &q, &o);
        if (n < 1 || rep[0] != 1) /* R_PENDING: ask enqueued */
            upark();
        call[1] = 2; /* clipboard */
        if (usend(3, call, 4) != 0)
            upark();
        n = urecv(0, rep, 4, &s, &q, &o);
        if (n < 1 || rep[0] != (uint64_t)-1) /* R_DENY: denied */
            upark();
    }
    /* S4a display legs: clear + 3 bars through the gui server.
     * Words pack lanes (xy = x<<16|y, wh = w<<16|h); GUI_WIDTH×GUI_HEIGHT
     * needs <=10 bits per lane. Color is 32-bit XRGB in the low 32 bits of
     * word 3 (the server casts buf[3] to uint32_t). Legs: clear below
     * chrome (0,20)+800x580; chrome strip is server-painted + 3 full-width
     * 100px bars (red y=100, green y=250,
     * blue y=400). Geometry is server-validated (rect_fill_ok over the
     * GUI_WIDTH-wide stride paint walk: idx = (y+row)*GUI_WIDTH+(x+col),
     * byte offset idx*4). Each leg: SEND EP10 (expect 0) + RECV EP0
     * (expect [R_OK=0]); any deviation parks marker-free (no
     * GUI: fill ok ever prints). */
    {
        uint64_t fill[4];
        uint64_t rep[4];
        unsigned long s = 0, q = 0, o = 0;
        long n;
        /* Clear below chrome (0,20)+800x580; chrome strip is server-painted */
        fill[0] = 6;
        fill[1] = (0UL << 16) | 20UL;
        fill[2] = (800UL << 16) | 580UL;
        fill[3] = COLOR_BLACK;
        if (usend(10, fill, 4) != 0)
            upark();
        n = urecv(0, rep, 4, &s, &q, &o);
        if (n < 1 || rep[0] != 0)
            upark();
        /* Red bar at y=100, height 100 */
        fill[0] = 6;
        fill[1] = (0UL << 16) | 100UL;
        fill[2] = (800UL << 16) | 100UL;
        fill[3] = COLOR_RED;
        if (usend(10, fill, 4) != 0)
            upark();
        n = urecv(0, rep, 4, &s, &q, &o);
        if (n < 1 || rep[0] != 0)
            upark();
        /* Green bar at y=250, height 100 */
        fill[0] = 6;
        fill[1] = (0UL << 16) | 250UL;
        fill[2] = (800UL << 16) | 100UL;
        fill[3] = COLOR_GREEN;
        if (usend(10, fill, 4) != 0)
            upark();
        n = urecv(0, rep, 4, &s, &q, &o);
        if (n < 1 || rep[0] != 0)
            upark();
        /* Blue bar at y=400, height 100 */
        fill[0] = 6;
        fill[1] = (0UL << 16) | 400UL;
        fill[2] = (800UL << 16) | 100UL;
        fill[3] = COLOR_BLUE;
        if (usend(10, fill, 4) != 0)
            upark();
        n = urecv(0, rep, 4, &s, &q, &o);
        if (n < 1 || rep[0] != 0)
            upark();
    }
    /* S4b pilot: create surface 0 40x30, fill 20x10 at (5,5) white, compose.
     * Tag shapes (Task 3 RPCs on EP10): SURF_CREATE [7, sid, wh, flags],
     * FILL [6, xy, wh, color] (surface-local once owned), COMPOSE [9].
     * Each leg: SEND EP10 (expect 0) + RECV EP0 (expect [R_OK=0]); any
     * deviation parks marker-free (COMPOSE prints GUI: composed ok
     * unconditionally on a valid [9], so the guards keep that marker
     * honest). Immediates only, no literals, no globals. */
    {
        uint64_t m[4];
        uint64_t rep[4];
        unsigned long s = 0, q = 0, o = 0;
        long n;
        m[0] = 7;
        m[1] = 0;
        m[2] = (40u << 16) | 30u;
        m[3] = 0;
        if (usend(10, m, 4) != 0)
            upark();
        n = urecv(0, rep, 4, &s, &q, &o);
        if (n < 1 || rep[0] != 0)
            upark();
        m[0] = 6;
        m[1] = (5u << 16) | 5u;
        m[2] = (20u << 16) | 10u;
        m[3] = 0xFFFFFFFFu;
        if (usend(10, m, 4) != 0)
            upark();
        n = urecv(0, rep, 4, &s, &q, &o);
        if (n < 1 || rep[0] != 0)
            upark();
        m[0] = 9;
        if (usend(10, m, 1) != 0)
            upark();
        n = urecv(0, rep, 4, &s, &q, &o);
        if (n < 1 || rep[0] != 0)
            upark();
    }
    upark();
}

/* Thread B: recv ping -> notify A -> reply pong -> park. */
__attribute__((section(".utext"), noinline)) void user_b_main(void)
{
    uint64_t buf[4];
    uint64_t pong[2];
    unsigned long snd;
    unsigned long qb;
    unsigned long ovf;
    long n;
    pong[0] = 'p';
    pong[1] = 'g';
    n = urecv(1, buf, 4, &snd, &qb, &ovf);
    uputc('B');
    uputc((char)('0' + snd)); /* kernel-stamped sender: must be 0 */
    uputc((char)('0' + ovf)); /* must be 0: ping fits */
    uputs_n(buf, n);
    unotify(0, 1);
    usend(0, pong, 2);
    upark();
}

/* mem_server_main: receives root caps at boot, handles frame allocation
 * IPC. Main loop: wait for requests, handle them, reply. */
__attribute__((section(".utext"), noinline)) void mem_server_main(void)
{
    uint64_t buf[4];
    unsigned long snd;
    unsigned long qb;
    unsigned long ovf;
    long n;

    uputc('M');
    uputc('E');
    uputc('M');
    uputc('\n');

    /* Main loop: wait for requests, handle them, reply */
    for (;;)
    { /* bound: ∞ — service loop */
        n = urecv(2, buf, 4, &snd, &qb, &ovf);
        if (n < 1)
        {
            /* Empty or invalid: reply error */
            uint64_t resp[1] = {(uint64_t)RESP_ERR};
            usend(snd, resp, 1);
            continue;
        }

        long req = (long)buf[0];
        long rc = RESP_ERR;

        switch (req)
        {
        case REQ_ALLOC: {
            /* Allocate a frame: kernel V2_INV_PT_ALLOC does the work */
            rc = (long)u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
            break;
        }
        case REQ_MAP: {
            /* Map: args = cap_slot, vpn */
            if (n >= 3)
            {
                rc = (long)u_invoke(V2_INV_MAP, buf[1], buf[2], 0);
            }
            break;
        }
        case REQ_UNMAP: {
            /* Unmap: args = vpn */
            if (n >= 2)
            {
                rc = (long)u_invoke(V2_INV_UNMAP, buf[1], 0, 0);
            }
            break;
        }
        default:
            rc = RESP_ERR;
            break;
        }

        uint64_t resp[1] = {(uint64_t)rc};
        usend(snd, resp, 1);
    }
}

/* test_cap_thread: exercises the capability system end-to-end
 * PT_ALLOC → MAP → WRITE (real frame) → DIRECT read of the mapped VA
 * (no syscall) → READ invoke → CAP OK. vpn 0 maps VA 0x80800000 (the
 * frame window base, kernel/ipc.h V2_U_FRAME_BASE). Pattern bytes are
 * built from a runtime variable: a 64-bit literal loaded by U-mode code
 * would pull a literal pool into kernel .rodata (U=0) and fault. */
__attribute__((section(".utext"), noinline)) void test_cap_thread(void)
{
    long i;
    int n_ok;
    uputc('C');
    uputc('A');
    uputc('P');
    uputc('\n');

    /* Step 1: PT_ALLOC — allocate a frame, get a cap in our table */
    long rc = u_invoke(V2_INV_PT_ALLOC, 0, 0, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }

    /* Step 2: MAP — map the frame at VPN 0. (vpn 0x200 >= V2_VPN_SLOTS
     * is now correctly rejected by the kernel since Task 3.) */
    rc = u_invoke(V2_INV_MAP, 0, 0, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }

    /* Step 3: WRITE — the invoke copies this 8-byte pattern word (two
     * 0xcafebeef uint32 lanes) into the REAL frame backing vpn 0. The
     * pattern bytes are built from a runtime value x: the compiler would
     * otherwise constant-fold past the FAIL/PARK branches (rc is provably
     * 0 there) and pool the 8-byte pattern into kernel .text, where U-mode
     * cannot read it (load page fault). Feeding the stack address of pat
     * into x makes the value genuinely runtime and defeats the fold. */
    uint64_t pat = 0;
    uint32_t x = 0xcafebeefUL ^ (uint32_t)(uintptr_t)&pat;
    volatile uint8_t *pb = (volatile uint8_t *)&pat;
    for (i = 0; i < 8; i++) /* bound: 8 (pattern bytes) */
        pb[i] = (uint8_t)(x >> (((uint32_t)i & 3) * 8));
    rc = u_invoke(V2_INV_WRITE, 0, (long)&pat, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }

    /* Step 4: DIRECT read of the mapped VA 0x80800000 (vpn 0) — no
     * syscall. The CPU walks the real leaf PTE installed by MAP, so the
     * 2 matching uint32 lanes prove the mapping is real hardware. */
    volatile uint32_t *va = (volatile uint32_t *)0x80800000UL;
    n_ok = 0;
    for (i = 0; i < 2; i++) /* bound: 2 (pattern uint32 lanes) */
        if (va[i] == x)
            n_ok++;
    if (n_ok != 2)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    /* DU marker: every word matched through the real leaf PTE */
    uputc('D');
    uputc('U');
    uputc(':');
    uputc(' ');
    uputc('v');
    uputc('p');
    uputc('n');
    uputc('0');
    uputc(' ');
    uputc('m');
    uputc('i');
    uputc('r');
    uputc('r');
    uputc('o');
    uputc('r');
    uputc('e');
    uputc('d');
    uputc(' ');
    uputdec(n_ok);
    uputc('/');
    uputc('2');
    uputc('\n');

    /* Step 5: READ — the invoke copies the 8-byte word back from the real
     * frame into the user buffer; the pattern bytes must still match. */
    uint64_t rb = 0;
    rc = u_invoke(V2_INV_READ, 0, (long)&rb, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    {
        const volatile uint8_t *rbb = (const volatile uint8_t *)&rb;
        for (i = 0; i < 8; i++) /* bound: 8 (read-back bytes) */
            if (rbb[i] != (uint8_t)(x >> (((uint32_t)i & 3) * 8)))
            {
                uputc('F');
                uputc('A');
                uputc('I');
                uputc('L');
                upark();
            }
    }

    uputc('O');
    uputc('K');
    uputc('\n');

    /* ---- Negative tests: prove fail-closed behavior (Task 8) ----
     * Each test expects rc<0; a 'P' is printed on each success. After all
     * four pass, a lone `NP` line is emitted. The gate asserts that marker
     * whole-line, so start it on a fresh line (otherwise it is a suffix of
     * the "PPPP" run and only a substring match). */

    /* 1. MAP bad slot: slot V2_CAP_SLOTS (out of bounds) must be rejected. */
    rc = u_invoke(V2_INV_MAP, 0, 0, 0x200);
    if (rc >= 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    uputc('P');

    /* 2. READ to a pointer inside the text region (0x80400000..0x80600000)
     *    must fail the data-range check (hardening proof). */
    volatile uint64_t *text_ptr = (volatile uint64_t *)0x80400000UL;
    rc = u_invoke(V2_INV_READ, 0, (long)text_ptr, 0);
    if (rc >= 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    uputc('P');

    /* 3. UNMAP vpn 0, then READ must fail (mapping gone). */
    rc = u_invoke(V2_INV_UNMAP, 0, 0, 0);
    if (rc != 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    rc = u_invoke(V2_INV_READ, 0, (long)&rb, 0);
    if (rc >= 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    uputc('P');

    /* 4. READ to a pointer past the data region (0x80800000+) must fail. */
    volatile uint64_t *oob_ptr = (volatile uint64_t *)0x80800000UL;
    rc = u_invoke(V2_INV_READ, 0, (long)oob_ptr, 0);
    if (rc >= 0)
    {
        uputc('F');
        uputc('A');
        uputc('I');
        uputc('L');
        upark();
    }
    uputc('P');

    uputc('\n'); /* close the per-test P run: NP must be its own line */
    uputc('N');
    uputc('P');
    uputc('\n'); /* negative-passed */

    /* ---- R1.1 cross-thread stack probe (the gate's QEMU proof) ----
     * tid 7 reads UBASE_STACK, the VA the kernel pins to tid 0's private
     * stack base (linker.ld .ustack_anchor, checked at boot by "XREAD:
     * tid=0 stack base ok"). With a private l0_stack table per thread,
     * tid 7 has NO leaf for that VA, so this load traps ("[fault] tcb=7
     * ... addr=0x81000000") and the kernel retires tid 7 via the R1.5
     * reclaim (equivalent to the udie() this replaces). If the mapping
     * ever regresses (tid 0's stack reachable from tid 7), the load
     * returns and the marker below prints; the gate pins it ABSENT
     * (fail-closed inverse assertion).
     *
     * The probe lives HERE, not in moonsh (tid 1), so the inevitable trap
     * retires this throwaway scratch thread instead of parking the shell
     * before its prompt. The demo's own markers (CAP/OK/DU/NP) all printed
     * above, so retirement cannot erase them. */
    volatile uint8_t *other_stack = (volatile uint8_t *)0x81000000UL;
    uint8_t v = *other_stack; /* faults unless another thread's stack leaked in */
    (void)v;
    uputc('X');
    uputc('R');
    uputc('E');
    uputc('A');
    uputc('D');
    uputc(':');
    uputc(' ');
    uputc('t');
    uputc('i');
    uputc('d');
    uputc('=');
    uputc('7');
    uputc(' ');
    uputc('r');
    uputc('e');
    uputc('a');
    uputc('d');
    uputc(' ');
    uputc('t');
    uputc('i');
    uputc('d');
    uputc('=');
    uputc('0');
    uputc(' ');
    uputc('s');
    uputc('t');
    uputc('a');
    uputc('c');
    uputc('k');
    uputc('\n');
    /* Reached ONLY on regression: park loudly rather than fall off. */
    upark();
}

/* Private per-thread stacks (R1.1). ustack_a is the .ustack_anchor section
 * that kernel/linker.ld pins first at UBASE_STACK (tid 0's window base); the
 * kernel asserts that at boot. Every other array is page-aligned in .ustack
 * so each tid's window can be mapped on its own. */
static uint8_t ustack_a[4096] __attribute__((section(".ustack_anchor"), aligned(4096)));
static uint8_t ustack_b[4096] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_m[4096] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_cap[4096] __attribute__((section(".ustack"), aligned(4096)));
/* S2 broker stacks: qrexec holds a v2_qpolicy_t (~4.1KB) plus its service
 * frame on-stack, so it gets an 8KB window; AdminVM's frame is small. */
/* S3 packet-plane stacks: firewall holds a 16-rule table plus its service
 * frame; net's frame is small. Both 4KB (mirror ustack_adminvm). */
static uint8_t ustack_fw[4096] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_net[4096] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_qrexec[8192] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_adminvm[4096] __attribute__((section(".ustack"), aligned(4096)));
/* FDE stacks (Task 3): vault holds a KEK table + VMK slot + service frame
 * on-stack (4KB mirrors the broker small frames); cryptblk holds FS +
 * DMA-adjacent staging on-stack (8KB, qrexec 8K precedent). */
static uint8_t ustack_vault[4096] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_crypt[8192] __attribute__((section(".ustack"), aligned(4096)));
/* S4a GUI stack: the display server holds its FILL service frame on-stack
 * (8KB, qrexec/cryptblk 8K precedent — no DMA staging, but the RECV
 * service frame plus bind-time scan locals mirror the broker shape). */
static uint8_t ustack_gui[8192] __attribute__((section(".ustack"), aligned(4096)));

/* Boot assertion (Task 4 follow-up b): the qrexec U-stack window must fit
 * the policy frame with headroom; a short window fails the build, never
 * boots into a stack overflow. */
_Static_assert(sizeof(ustack_qrexec) >= 8192, "qrexec U-stack must be >= 8KB (v2_qpolicy_t ~4.1KB)");
/* FDE boot assertions (Task 3): vault frame + cryptblk staging minima. */
_Static_assert(sizeof(ustack_vault) >= 4096, "vault U-stack must be >= 4KB (KEK table + VMK slot)");
_Static_assert(sizeof(ustack_crypt) >= 8192, "cryptblk U-stack must be >= 8KB (FS + DMA staging)");
/* S4a boot assertion: gui service-frame minimum (qrexec 8K precedent). */
_Static_assert(sizeof(ustack_gui) >= 8192, "gui U-stack must be >= 8KB (FILL service frame)");

/* Register each tid's private window with the kernel model BEFORE
 * pagetable_init() consumes it. kboot.c then reads each top back through
 * vm_ustack_top(). Runs pre-MMU in S-mode (no SUM games, no paging).
 * Returns 0 when every window registered, -1 if the model rejected any
 * (overlap / out-of-region / empty): the caller must print a fail-closed
 * boot marker. The literal for that marker lives in kernel/kboot.c — this
 * TU may not emit .rodata (see the constraint above). */
__attribute__((section(".utext"), noinline)) int user_stacks_init(void)
{
    int bad = 0;
    bad |= vm_ustack_register(0, ustack_a, sizeof(ustack_a));
    bad |= vm_ustack_register(1, ustack_b, sizeof(ustack_b));
    bad |= vm_ustack_register(2, ustack_m, sizeof(ustack_m));
    bad |= vm_ustack_register(3, ustack_qrexec, sizeof(ustack_qrexec));
    bad |= vm_ustack_register(4, ustack_adminvm, sizeof(ustack_adminvm));
    bad |= vm_ustack_register(5, ustack_fw, sizeof(ustack_fw));
    bad |= vm_ustack_register(6, ustack_net, sizeof(ustack_net));
    bad |= vm_ustack_register(7, ustack_cap, sizeof(ustack_cap));
    bad |= vm_ustack_register(8, ustack_vault, sizeof(ustack_vault));
    bad |= vm_ustack_register(9, ustack_crypt, sizeof(ustack_crypt));
    bad |= vm_ustack_register(10, ustack_gui, sizeof(ustack_gui));
    return bad ? -1 : 0;
}
