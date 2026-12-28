/* libc fcntl/stat/mman: thin wrappers. */
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <errno.h>
#include <bits/ml_sys.h>
#include "file_open_stat.h"
#include "file_mmap.h"
#include "file_perms.h"
#include "file_namespace.h"
#include "file_sync.h"
#include "file_shm.h"
#include "file_at.h"
