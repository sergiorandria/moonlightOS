/* libc resource: rlimits (real stored table), getrusage (heap
 * high-water + tick clock), times, priorities (single user). */
#include <sys/resource.h>
#include <sys/times.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <bits/ml_sys.h>

long __ml_ret(long r);

#include "resource_limits.h"

#include "resource_usage.h"

#include "resource_ulimit.h"
