/* v2 U-mode payloads (Stage 2; display demo S4d/S4e). Freestanding, linked
 * into .utext/.ustack.
 * CONSTRAINT (Stage-1, documented): no string literals, no globals here.
 * Literals would land in kernel .rodata (U=0, fault on U access) and gp
 * points at the kernel small-data area. Everything below is immediates +
 * stack locals, so code runs with any gp. Stage 3 (ELF loader) lifts this
 * with per-process gp + private rodata.
 *
 * Contents:
 *  - user_a_main (thread 0): compositor client demo. Sends WM_CREATE,
 *    WM_FILL, WM_TITLE, WM_TEXT and COMPOSE to the display server (tid 10),
 *    then WM_DESTROY for both windows so the desktop starts clean, and parks
 *    after the final reply; the server prints the success marker.
 *  - user_b_main (thread 1 fallback): the V2_C ping-pong responder, used only
 *    when shell.elf fails to spawn. The shipped image runs the shell, so no
 *    peer sends it a ping.
 *  - mem_server_main (thread 2 fallback): liveness-only responder, used only
 *    when mem_server.elf fails to spawn.
 *  - test_cap_thread (thread 7): capability demo plus the R1.1 cross-thread
 *    stack probe.
 * The retired in-kernel ping-pong transcript stays pinned by
 * tests/test_v2ipc.c and the V2_C.thy demos instead of a boot marker.
 *
 * Message bytes travel only via the kernel endpoint (copy IN + copy OUT).
 * Each thread runs on its own private stack window (R1.1, one window per tid
 * at UBASE_STACK) and no shared U-mode-WRITABLE stack or data page is
 * mapped: the old .udata megapage is gone. Two shared mappings remain,
 * neither U-mode-writable data: (a) the kernel image (l0_k) is mapped into
 * every VSpace but is S-only (PTE_U clear), so U-mode cannot reach it;
 * (b) the virtio transport pages (VIRTIO0_BASE) are the SAME physical pages
 * mapped into more than one service thread (tid 6 net + tid 8 vault at the
 * same UVA 0x80A00000, plus tid 9/tid 10 at their own UVAs) — genuine
 * residual U-mode sharing, which R1.2 / Task 1.2 removes. .utext is RX. */
#include <stdint.h>

#include "kinternal.h" /* T_APP_FIRST/T_APP_LAST: the app compartment range */
#include "stack_layout.h" /* vm_ustack_register: R1.1 private stacks */

#define V2_YIELD 0
#define V2_PUTC 1
#define V2_PARK 2
#define V2_SEND 3
#define V2_RECV 4
#define V2_NOTIFY 5
#define V2_INVOKE 7

/* Liveness probe (mirrors services/ipc_protocol.h: the kernel cannot include
 * the userspace header). */
#define MSG_PING 0xF002
#define MSG_PONG 0xF003
#define RESP_ERR -1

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
#define V2_INV_PT_FREE 19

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

/* S4d display RPC: one SEND to the display server (tid 10) and one reply
 * RECV on EP0. Every accepted call answers non-negative: a status for most,
 * the chosen window id for WM_CREATE. A negative reply (or a bad send) parks
 * the caller marker-free. */
__attribute__((section(".utext"), noinline)) static void gui_call(uint64_t *m, unsigned long n)
{
    uint64_t rep[4];
    unsigned long s = 0, q = 0, o = 0;
    if (usend(10, m, n) != 0)
        upark();
    if (urecv(0, rep, 4, &s, &q, &o) < 1 || (long)rep[0] < 0)
        upark();
}

/* Thread A: compositor client demo. This is the only in-kernel U-mode
 * client: it creates two overlapping windows in the display server, paints
 * their client areas and text, then asks for a compose. Every call is
 * SEND EP10 + reply RECV EP0, so the thread blocks on the gui service
 * instead of spinning, and any denial parks marker-free (the server prints
 * "GUI: composed ok" only after accepting the whole chain). */
__attribute__((section(".utext"), noinline)) void user_a_main(void)
{
    uint64_t m[4];

    /* Message layout (userspace/gui/display.h): word 0 is tag | id << 32,
     * then xy, then the call's payload words. The id left the payload when
     * it outgrew the two bits WM_TEXT used to steal from x/y. */

    /* Window 0 "Files": outer (330,150) 360x220, over the console's right
     * half like a real desktop window. */
    m[0] = 7; /* GUI_RPC_WM_CREATE, id 0 */
    m[1] = (330UL << 16) | 150UL;
    m[2] = (360UL << 16) | 220UL;
    gui_call(m, 3);
    /* Title, four bytes at a time: "File" then "s". */
    m[0] = 13; /* GUI_RPC_WM_TITLE, id 0 */
    m[1] = 0;
    m[2] = (uint64_t)'F' | ((uint64_t)'i' << 8) | ((uint64_t)'l' << 16) | ((uint64_t)'e' << 24);
    gui_call(m, 3);
    m[1] = 4;
    m[2] = (uint64_t)'s';
    gui_call(m, 3);
    /* Window 1 "Monitor": outer (390,250) 340x200, cascaded over 0. */
    m[0] = (1UL << 32) | 7;
    m[1] = (390UL << 16) | 250UL;
    m[2] = (340UL << 16) | 200UL;
    gui_call(m, 3);
    m[0] = (1UL << 32) | 13;
    m[1] = 0;
    m[2] = (uint64_t)'M' | ((uint64_t)'o' << 8) | ((uint64_t)'n' << 16) | ((uint64_t)'i' << 24);
    gui_call(m, 3);
    m[1] = 4;
    m[2] = (uint64_t)'t' | ((uint64_t)'o' << 8) | ((uint64_t)'r' << 16);
    gui_call(m, 3);
    /* Client area of window 0 (354x193): a file browser, painted entirely
     * by the client. The server never writes here - it only blits the
     * surface - so this is the same hierarchy a real app would use, just
     * exercised from the in-kernel demo. w2 packs (12-bit rgb, w, h) in
     * 10-bit fields, so every rect below stays under 1024 pixels wide. */
    m[0] = 10; /* GUI_RPC_WM_FILL, id 0 */
    m[1] = 0;                       /* white page */
    m[2] = (0xFFFUL << 20) | (354UL << 10) | 193UL;
    gui_call(m, 3);
    m[1] = 0;                       /* menu strip, XP's light chrome grey */
    m[2] = (0xAAAUL << 20) | (354UL << 10) | 21UL;
    gui_call(m, 3);
    m[1] = (0UL << 16) | 21UL;      /* 1px rule under the menu strip */
    m[2] = (0x888UL << 20) | (354UL << 10) | 1UL;
    gui_call(m, 3);
    m[1] = (0UL << 16) | 22UL;      /* task pane: XP's blue sidebar */
    m[2] = (0x7ADUL << 20) | (116UL << 10) | 171UL;
    gui_call(m, 3);
    m[1] = (116UL << 16) | 22UL;    /* divider beside the sidebar */
    m[2] = (0x48AUL << 20) | (1UL << 10) | 171UL;
    gui_call(m, 3);
    /* Sidebar rows, then the file rows in the list pane. */
    m[1] = (8UL << 16) | 36UL;
    m[2] = (0xDEFUL << 20) | (100UL << 10) | 1UL;
    gui_call(m, 3);
    m[1] = (8UL << 16) | 60UL;
    gui_call(m, 3);
    m[1] = (8UL << 16) | 84UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 40UL;
    m[2] = (0xEDCUL << 20) | (210UL << 10) | 1UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 66UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 92UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 118UL;
    gui_call(m, 3);
    m[1] = (128UL << 16) | 144UL;
    gui_call(m, 3);
    /* Client area of window 1 (334x173): a dark instrument panel with a
     * five-bar chart. Same rule: every pixel is the client's own. */
    m[0] = (1UL << 32) | 10;
    m[1] = 0;
    m[2] = (0x013UL << 20) | (334UL << 10) | 173UL;
    gui_call(m, 3);
    m[1] = (10UL << 16) | 20UL;     /* plot frame: top, left, base */
    m[2] = (0x666UL << 20) | (300UL << 10) | 1UL;
    gui_call(m, 3);
    m[1] = (10UL << 16) | 20UL;
    m[2] = (0x666UL << 20) | (1UL << 10) | 131UL;
    gui_call(m, 3);
    m[1] = (10UL << 16) | 150UL;
    m[2] = (0x666UL << 20) | (300UL << 10) | 1UL;
    gui_call(m, 3);
    /* Five green bars, 30px wide on a 55px pitch, growing from the base. */
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 40UL;
    m[1] = (30UL << 16) | 110UL;
    gui_call(m, 3);
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 70UL;
    m[1] = (85UL << 16) | 80UL;
    gui_call(m, 3);
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 55UL;
    m[1] = (140UL << 16) | 95UL;
    gui_call(m, 3);
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 95UL;
    m[1] = (195UL << 16) | 55UL;
    gui_call(m, 3);
    m[2] = (0x4C6UL << 20) | (30UL << 10) | 60UL;
    m[1] = (250UL << 16) | 90UL;
    gui_call(m, 3);
    /* Window 0's menu row: "File" "Edit" "View" in white on the blue band
     * at client y=3. The window's NAME belongs to the server's caption - a
     * client that paints its own title again would put two captions on one
     * window - so the client's top band is a menu bar, exactly as an XP app
     * uses that row. Each label is one 4-cell run at its own x. The band is
     * the palette's light grey (VGA 7) so the text background matches the
     * fill exactly: a glyph cell must never show a different shade. */
    m[0] = 11; /* GUI_RPC_WM_TEXT, id 0 */
    m[2] = (4UL << 16) | (7UL << 8) | 0UL; /* len, bg VGA 7 (== 0xAAA band), fg 0 */
    m[1] = (8UL << 16) | 3UL;
    m[3] = (uint64_t)'F' | ((uint64_t)'i' << 8) | ((uint64_t)'l' << 16) | ((uint64_t)'e' << 24);
    gui_call(m, 4);
    m[1] = (56UL << 16) | 3UL;
    m[3] = (uint64_t)'E' | ((uint64_t)'d' << 8) | ((uint64_t)'i' << 16) | ((uint64_t)'t' << 24);
    gui_call(m, 4);
    m[1] = (104UL << 16) | 3UL;
    m[3] = (uint64_t)'V' | ((uint64_t)'i' << 8) | ((uint64_t)'e' << 16) | ((uint64_t)'w' << 24);
    gui_call(m, 4);
    /* "MON" in window 1 at client (10,4), light green on the dark panel. */
    m[0] = (1UL << 32) | 11;
    m[1] = (10UL << 16) | 4UL;
    m[2] = (4UL << 16) | (0UL << 8) | 10UL;
    m[3] = (uint64_t)'M' | ((uint64_t)'O' << 8) | ((uint64_t)'N' << 16);
    gui_call(m, 4);
    /* Compose: proves the windows reached the server and paint in order. */
    m[0] = 9; /* GUI_RPC_COMPOSE */
    gui_call(m, 1);
    /* Both demo windows are scaffolding, not applications: the fake file
     * browser and the bar chart exist to drive WM_CREATE/FILL/TEXT/COMPOSE
     * through the real client path once. Leaving them on screen parks two
     * dead windows over the console for the rest of the session, so the demo
     * takes them down again - and the two WM_DESTROY calls prove teardown
     * the same way the paint calls above proved creation. */
    m[0] = 8; /* GUI_RPC_WM_DESTROY, id 0 */
    gui_call(m, 1);
    m[0] = (1UL << 32) | 8;
    gui_call(m, 1);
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

/* mem_server_main: in-kernel fallback used only if the initrd ELF fails to
 * spawn (kboot sets this sepc first, elf_loader_spawn overwrites it). It is
 * a liveness service: MSG_PING -> MSG_PONG, everything else refused. It
 * cannot serve another thread's memory because V2_INVOKE acts on `cur`
 * (this thread); see userspace/mem_server/v2_main.c and finding S6. */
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

    for (;;)
    { /* bound: ∞ — service loop */
        n = urecv(2, buf, 4, &snd, &qb, &ovf);
        if (n < 1)
            continue;
        uint64_t resp[1] = {((long)buf[0] == (long)MSG_PING)
                                ? (uint64_t)MSG_PONG
                                : (uint64_t)RESP_ERR};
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
/* tid 1 is the shell: the deepest userspace stack in the image. Its applets
 * (pkg parsing, sort/uniq buffers, the demo scripts) are written to keep big
 * buffers static, but a few frames deep plus a script recursion still needs
 * more than the 4 KB broker stacks: "pkg avail" faulted at tid=1 with the
 * old size. 16 KB is the shell's own window (V2_STACK_REGION has room for
 * every thread at this size). */
static uint8_t ustack_b[16384] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_m[4096] __attribute__((section(".ustack"), aligned(4096)));
static uint8_t ustack_cap[4096] __attribute__((section(".ustack"), aligned(4096)));
/* S2 broker stacks: qrexec holds a v2_qpolicy_t (~4.1KB) plus its service
 * frame on-stack, so it gets an 8KB window; AdminVM's frame is small. */
/* S3 packet-plane stacks: firewall holds a 16-rule table plus its service
 * frame; net's frame is small. Both 4KB (mirror ustack_adminvm). */
static uint8_t ustack_fw[4096] __attribute__((section(".ustack"), aligned(4096)));
/* 8KB: net_main keeps the RX copy + parked datagram (≈3.0KB) live across the
 * whole service loop, and the receive helpers add a 1.4KB UDP slot on top;
 * 4KB overflowed into the unmapped page above the window on the DHCP/DNS
 * paths (fault tcb=6). Mirrors ustack_crypt. */
static uint8_t ustack_net[8192] __attribute__((section(".ustack"), aligned(4096)));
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
/* S6 app compartments (tids 11..19): one 8 KB stack each, the same size the
 * display server and cryptblk take. An app is a small event-driven program
 * (paint + input), so 8 KB is generous; the point of a per-slot array is
 * that every app slot is registered at boot even though the slot is T_DEAD
 * until the desktop spawns something into it. The 2 MB region holds all
 * twenty windows at this size with room to spare. */
static uint8_t ustack_app[T_APP_LAST - T_APP_FIRST + 1][8192]
    __attribute__((section(".ustack"), aligned(4096)));

/* Boot assertion (Task 4 follow-up b): the qrexec U-stack window must fit
 * the policy frame with headroom; a short window fails the build, never
 * boots into a stack overflow. */
_Static_assert(sizeof(ustack_qrexec) >= 8192, "qrexec U-stack must be >= 8KB (v2_qpolicy_t ~4.1KB)");
/* FDE boot assertions (Task 3): vault frame + cryptblk staging minima. */
_Static_assert(sizeof(ustack_vault) >= 4096, "vault U-stack must be >= 4KB (KEK table + VMK slot)");
_Static_assert(sizeof(ustack_crypt) >= 8192, "cryptblk U-stack must be >= 8KB (FS + DMA staging)");
/* S4a boot assertion: gui service-frame minimum (qrexec 8K precedent). */
_Static_assert(sizeof(ustack_gui) >= 8192, "gui U-stack must be >= 8KB (FILL service frame)");
/* Net service: net_main + the UDP slot a receive helper copies through. */
_Static_assert(sizeof(ustack_net) >= 8192, "net U-stack must be >= 8KB (RX copy + UDP slot)");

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
    for (int t = T_APP_FIRST; t <= T_APP_LAST; t++)
        bad |= vm_ustack_register(t, ustack_app[t - T_APP_FIRST], sizeof(ustack_app[0]));
    return bad ? -1 : 0;
}
