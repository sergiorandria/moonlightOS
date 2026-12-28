/* libc semaphore: unnamed via memory + yield-spin; named via
 * reference-counted in-memory registry backed by VFS presence. */
#include <semaphore.h>
#include <fcntl.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#include "sem_unnamed.h"

#include "sem_named_state.h"

#include "sem_named.h"
