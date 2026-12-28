/* libc stdio: vsnprintf core + unbuffered FILE over fds. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <sys/stat.h>
#include <wchar.h>
#include <bits/ml_sys.h>

long __ml_ret(long r);

#include "stdio_vsnprintf_core.h"
#include "stdio_vsnprintf.h"
#include "stdio_print.h"
#include "stdio_memstream.h"
#include "stdio_tmpfile.h"
#include "stdio_file.h"
#include "stdio_error.h"
