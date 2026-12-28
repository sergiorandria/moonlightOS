/* libc stdlib: exit, atoi/strtol, K&R malloc, qsort, rand. */
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <float.h>
#include <inttypes.h>
#include <limits.h>
#include <math.h>
#include <signal.h>
#include <stdint.h>
#include <spawn.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <time.h>
#include <bits/ml_sys.h>

long __ml_ret(long r);

#include "stdlib_exit.h"
#include "stdlib_numbers.h"
#include "stdlib_strtod.h"
#include "stdlib_random.h"
#include "stdlib_qsort.h"
#include "stdlib_malloc.h"
#include "stdlib_process.h"
#include "stdlib_temp.h"
#include "stdlib_misc.h"
#include "stdlib_drand48.h"
#include "stdlib_malloc_info.h"
