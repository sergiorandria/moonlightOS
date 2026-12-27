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

#include "user_defs.h"
#include "user_ecall.h"
#include "user_a.h"
#include "user_b.h"
#include "user_cap.h"
#include "user_stacks.h"
