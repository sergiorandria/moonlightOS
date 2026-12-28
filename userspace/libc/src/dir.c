/* libc dir: real enumeration over getdents64. DIR holds a small
 * readahead buffer; telldir/seekdir are entry offsets (d_off). */
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <bits/ml_sys.h>

long __ml_ret(long r);

#include "dir_state.h"

#include "dir_open.h"

#include "dir_read.h"

#include "dir_seek.h"

#include "dir_scandir.h"
