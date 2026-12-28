/* libc sysvipc: System V IPC (message queues, semaphores,
 * shared memory) as process-shared tables. The single address space
 * makes the tables visible to every thread/process; blocking uses
 * pthread condvars, permissions honor uid/gid/mode, SEM_UNDO is
 * tracked per thread and rolled back on semop failure/exit paths.
 * ftok() folds a file's (dev,ino) with the project id. */
#include <sys/msg.h>
#include <sys/sem.h>
#include <sys/shm.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <pthread.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include "sysvipc_core.h"
#include "sysvipc_msg.h"
#include "sysvipc_msg_recv.h"
#include "sysvipc_sem.h"
#include "sysvipc_sem_ctl.h"
#include "sysvipc_shm.h"
