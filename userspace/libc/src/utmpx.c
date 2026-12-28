/* libc utmpx: file-backed user accounting. Records are
 * fixed-size; the file is a flat array indexed by slot. pututxline
 * matches LOGIN/USER entries by (line,id) like glibc. */
#include <utmpx.h>
#include <paths.h>
#include <string.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

#include "utmpx_state.h"

#include "utmpx_read.h"

#include "utmpx_lookup.h"

#include "utmpx_put.h"
