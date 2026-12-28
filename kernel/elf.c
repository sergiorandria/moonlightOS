/* kernel/elf.c - ELF64 loader (frames + caps side). Validation lives in
 * elf.h (v2_elf_plan); this file only executes an already-validated plan.
 *
 * Host-testable: tests/test_elf.c includes this file with V2_FRAME_PTR
 * pointed at a host array and its own frame_alloc_slot/frame_release, so
 * the copy bounds and the rollback path run under ASan/UBSan. */
#include "elf.h"
#include "caps.h"
#include "ipc.h"

#include "elf_frame.h"

#include "elf_map.h"

#include "elf_rollback.h"

#include "elf_load_at.h"

#include "elf_load.h"
