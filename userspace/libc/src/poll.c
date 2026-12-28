/* libc poll/select/epoll over the kernel readiness core. epoll fds
 * are real kernel objects (pipe-backed event queues); the interest
 * list lives in libc, readiness is re-polled per wait. */
#include <poll.h>
#include <sys/epoll.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <unistd.h>
#include <bits/ml_sys.h>
#include <bits/ml_fd.h>
#include "poll_managed.h"
#include "poll_select.h"
#include "poll_epoll_core.h"
#include "poll_epoll_ctl.h"
#include "poll_epoll_wait.h"
