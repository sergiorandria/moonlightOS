/* libc aio: POSIX async I/O over a worker thread pool.
 * Queue depth is bounded (64); workers run pread/pwrite/fsync and
 * mark completion, then fire the sigevent (NONE/THREAD/SIGNAL).
 * aio_suspend polls with nanosleep; aio_cancel drops queued items. */
#include <aio.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <unistd.h>
#include <time.h>

#include "aio_state.h"

#include "aio_workers.h"

#include "aio_submit.h"

#include "aio_status.h"

#include "aio_suspend.h"
