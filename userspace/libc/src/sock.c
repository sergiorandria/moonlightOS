/* libc sockets: BSD API over the kernel AF_UNIX/loopback-INET table.
 * send/recv map to sendto/recvfrom; sendmsg/recvmsg walk iovecs. */
#include <sys/socket.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <bits/ml_sys.h>

long __ml_ret(long r);

#include "sock_setup.h"

#include "sock_accept.h"

#include "sock_names.h"

#include "sock_xfer.h"

#include "sock_msg.h"

#include "sock_options.h"
