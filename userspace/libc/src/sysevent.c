/* libc sysevent: eventfd, timerfd, signalfd, inotify as
 * libc-managed fds (see bits/ml_fd.h). Numbers come from a private
 * range (>= ML_FD_BASE) so they never collide with kernel fds;
 * read/write/close/poll/fcntl/ioctl/lseek dispatch here through the
 * weak hooks in unistd.c, fcntl.c and poll.c.
 *
 * eventfd: counter + pipe wakeups (single wake byte per write,
 * counter authoritative, drained on read).
 * timerfd: manager thread arming clock_nanosleep, expirations as
 * uint64 counts through a pipe.
 * signalfd: __ml_sfd_register hook in signal.c appends siginfos for
 * masked signals; reads consume them.
 * inotify: watches snapshot stat/readdir state; read() re-polls and
 * synthesizes events (blocking reads nanosleep-poll). */
#include <sys/eventfd.h>
#include <sys/timerfd.h>
#include <sys/signalfd.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <stdlib.h>
#include <errno.h>
#include <unistd.h>
#include <time.h>
#include <bits/ml_sys.h>
#include <bits/ml_fd.h>

long __ml_ret(long r);
void __ml_sfd_register(void (*fn)(int));
#include "sysevent_core.h"
#include "sysevent_eventfd.h"
#include "sysevent_timerfd.h"
#include "sysevent_signalfd.h"
#include "sysevent_inotify.h"
#include "sysevent_dispatch.h"
