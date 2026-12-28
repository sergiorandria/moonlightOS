/* libc ptimer: POSIX per-process timers (timer_create/settime/
 * gettime/getoverrun/delete). One manager thread polls armed timers
 * every millisecond; expiry fires SIGEV_THREAD (callback thread),
 * SIGEV_SIGNAL (raise), or nothing (SIGEV_NONE). Overruns count
 * firings missed while a previous notification was outstanding. */
#include <time.h>
#include <signal.h>
#include <pthread.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <unistd.h>

#include "ptimer_state.h"

#include "ptimer_manager.h"

#include "ptimer_create.h"

#include "ptimer_settime.h"

#include "ptimer_query.h"
