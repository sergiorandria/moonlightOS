/* syscall_ipc.c - U-mode IPC syscalls: YIELD/PUTC/PARK/SEND/RECV/NOTIFY/WAIT.
 *
 * Split out of syscall.c (SOLID Sprint 1b, production-ready): the blocking
 * rendezvous IPC plane in one file; INVOKE operation classes live in
 * syscall_cap/mem/proc/qube.c (cf. seL4 src/object). */
#include <stdint.h>

#include "caps.h"
#include "kernel_monitor.h"
#include "kinternal.h"
#include "platform.h"

/* SIE fence mask comes via platform.h/kinternal.h (priv spec Ch.4). */

#include "ipc.h"
#include "ipc_deadlock.h"
#include "ipc_monitor.h"
#include "qube.h"

/* R2.6: the backpressure badge must not alias any device route, scheduler
 * wake, reserved stub badge or the pending-message badge. platform.h owns
 * the device values and this is the one TU where both namespaces meet, so
 * the kernel build fails if either header later moves a bit. The host pins
 * (test_v2ipc/test_irq) check the same disjointness. */
_Static_assert((V2_NOTIFY_FLOW & (NET_IRQ_BIT | BLK_IRQ_BIT | KBD_IRQ_BIT |
                                 MOUSE_IRQ_BIT | SERIAL_IRQ_BIT |
                                 CLOCK_WAKE_BIT | NET_TICK_BIT |
                                 RNG_IRQ_BIT_RESERVED | USB_IRQ_BIT_RESERVED |
                                 GPU_IRQ_BIT_RESERVED | SOUND_IRQ_BIT_RESERVED)) == 0,
               "R2.6: flow badge aliases a device notify bit");
_Static_assert((V2_NOTIFY_FLOW & V2_NOTIFY_MSG) == 0,
               "R2.6: flow badge aliases the pending-message badge");

#include "syscall_ipc_park.h"
#include "syscall_ipc_send.h"
#include "syscall_ipc_recv.h"
#include "syscall_ipc_notify.h"
#include "syscall_ipc_wait.h"
