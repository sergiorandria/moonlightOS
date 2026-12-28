/* libc inet: byte order + dotted-decimal + getaddrinfo/getnameinfo
 * (numeric + localhost; service names for well-known ports). */
#include <arpa/inet.h>
#include <netdb.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <limits.h>
#include "inet_order.h"
#include "inet_pton.h"
#include "inet_addrinfo.h"
#include "inet_host.h"
#include "inet_db.h"
