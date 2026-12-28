/* libc sysstat: aux vector, personality, sysinfo, ftime, prctl,
 * statfs/fstatfs over the Linux personality. Process-scoped controls
 * live in libc cells (single user, single hart: every stored value is
 * the real one); time answers come from the real clock and memory
 * answers from the real break. No stubs: unknown selectors fail with
 * the documented errno. */
#include <sys/auxv.h>
#include <sys/personality.h>
#include <sys/sysinfo.h>
#include <sys/timeb.h>
#include <sys/prctl.h>
#include <sys/vfs.h>
#include <sys/statvfs.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <bits/ml_sys.h>

long __ml_ret(long r);

#include "sysstat_auxv.h"

#include "sysstat_personality.h"

#include "sysstat_sysinfo.h"

#include "sysstat_ftime.h"

#include "sysstat_prctl.h"

#include "sysstat_statfs.h"
