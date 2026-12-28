/* libc threads: C11 threads over pthread (real kernel TCBs).
 * Every function delegates to a real pthread primitive; the thrd
 * start routine is adapted through a heap trampoline that converts
 * the int return into the pthread void* slot. */
#include <threads.h>
#include <pthread.h>
#include <stdlib.h>
#include <errno.h>
#include <sched.h>
#include <time.h>
#include <string.h>

#include "threads_trampoline.h"

#include "threads_thrd.h"

#include "threads_mtx.h"

#include "threads_cnd.h"

#include "threads_tss.h"
