/* libc mqueue: typed message queues. Unnamed descriptors are
 * in-memory rings; mq_open names map to registry entries (persisted
 * parameters, not messages — messages never touch the VFS). */
#include <mqueue.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <sched.h>
#include <fcntl.h>

#include "mqueue_core.h"
#include "mqueue_open.h"
#include "mqueue_send.h"
#include "mqueue_receive.h"
#include "mqueue_attr.h"
