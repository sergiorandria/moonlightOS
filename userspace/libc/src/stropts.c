/* libc stropts: STREAMS message compat over fd byte streams. No
 * STREAMS modules exist on this target, so there is no control channel:
 * isastream validates the fd and reports 0, the data part of every
 * message moves through read/write (short counts looped, nonblocking
 * EAGAIN passed through), control payloads are EINVAL, and attach
 * fails ENOSTR once the path itself checks out. */
#include <stropts.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <stddef.h>

#include "stropts_probe.h"

#include "stropts_get.h"

#include "stropts_put.h"

#include "stropts_attach.h"
