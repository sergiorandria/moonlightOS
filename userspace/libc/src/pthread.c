/* libc pthread: threads are real kernel TCBs (clone with a fresh
 * stack from the heap/mmap arena). Join/detach reaps via wait4 on the
 * child id. Mutexes/rwlocks/barriers/spinlocks use yield-spinning,
 * exact on a single hart. TLS keys are per-thread vectors keyed by
 * the TCB id (getpid).
 *
 * Host-sim branch (#ifndef __riscv): the same table/primitive logic
 * runs on host pthreads so unit tests exercise the real code; only
 * thread birth/identity/wait route to the host library. */
#include <pthread.h>
#include <unistd.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <bits/ml_sys.h>
#include "pthread_host.h"
#include "pthread_thread_core.h"
#include "pthread_thread.h"
#include "pthread_attr.h"
#include "pthread_mutex.h"
#include "pthread_cond.h"
#include "pthread_sync.h"
#include "pthread_tsd.h"
#include "pthread_sync_ext.h"
#include "pthread_thread_info.h"
#include "pthread_atfork.h"
#include "pthread_cleanup.h"
