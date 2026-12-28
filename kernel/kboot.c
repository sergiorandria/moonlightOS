/* kboot.c - boot orchestrator: module init + thread setup only.
 * Split over SOLID Sprint 1/1b (console/vm/device/sched/syscall/
 * elf_loader own their concerns; kboot only coordinates). */

#include <stdint.h>

#include "caps.h"
#include "dev_leaves.h"
#include "initrd.h"
#include "ipc.h"
#include "ipc_deadlock.h"
#include "irq.h"
#include "kinternal.h"
#include "qube.h"
#include "services.h" /* service/qube catalog + V2_BOOT_ISOLATED placement */
#include "stack_layout.h"
#include "uentry.h"

#include "kboot_qx.h"

void kboot(uint64_t hartid, const void *dtb)
{
#include "kboot_pre_mmu.h"

#include "kboot_paging.h"

#include "kboot_threads.h"

#include "kboot_services.h"

#include "kboot_qube.h"

#include "kboot_enter.h"

}
