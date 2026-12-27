/* sched.c - thread table, scheduler, kernel object state (SRP: scheduling).
 *
 * Split out of kboot.c (SOLID Sprint 1). Owns the runnable state machine
 * and the tick preemption policy. */
#include <stdint.h>

#include "caps.h"
#include "ipc.h"
#include "ipc_deadlock.h"
#include "kernel_monitor.h"
#include "kinternal.h"
#include "platform.h"
#include "power.h" /* v2_machine_reset: halt watchdog escalation */
#include "sched_pick.h" /* pure pick model (Isabelle V2_A bridge) */
#include "spinlock.h"   /* v2_bkl: SMP step-1 big kernel lock */
#include "uentry.h"     /* user_a_main (tid0 reset in smp_first_enter) */
#include "services.h" /* T_GUI: the tray-clock wake target */

#include "sched_state.h"
#include "sched_smp.h"
#include "sched_switch.h"
#include "sched_halt.h"
#include "sched_tick.h"
