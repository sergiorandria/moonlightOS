/* vm.c - Sv39 address spaces + PTE<->model sync (SRP: memory).
 *
 * Split out of kboot.c/syscall.c (SOLID Sprint 1b, production-ready):
 * page-table construction, hardware PTE install/clear, and the model-sync +
 * COW-break machinery. Matches kernel.h's vm.c.
 *
 * The frame pool (bitmap, cursor, wipe) lives in vm_frames.c; reached
 * via kinternal.h declarations, never a second definition here. */
#include <stdint.h>

#include "caps.h"
#include "dev_leaves.h"
#include "frame_copy.h"
#include "kinternal.h"
#include "platform.h"

/* R1.1 private stacks: single definition site for stack_layout.h's
 * model (boot registers windows; tests define their own copy). */
#define V2_STACK_LAYOUT_DEFINE
#include "stack_layout.h"

#include "vm_state.h"
#include "vm_pagetable.h"
#include "vm_pte.h"
#include "vm_frames_caps.h"
#include "vm_sync.h"
