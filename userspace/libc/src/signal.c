/* libc signal: in-process handler table + synchronous raise +
 * cross-thread delivery.
 *
 * raise() runs the installed handler immediately when the signal is
 * unblocked, otherwise marks it pending; sigprocmask unblocking flushes
 * pending handlers in signal order. kill() targets another thread's
 * kernel pending set; the target collects it at its next yield boundary
 * (__ml_poll_signals, called from sched_yield) and delivers locally.
 * SIGKILL/SIGSTOP are uncatchable. abort() raises SIGABRT first. */
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sched.h>
#include <unistd.h>
#include <time.h>
#include <bits/ml_sys.h>

#include "signal_state.h"
#include "signal_deliver.h"
#include "signal_api.h"
#include "signal_mask.h"
#include "signal_wait.h"
#include "signal_set.h"
#include "signal_misc.h"
