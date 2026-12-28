/* libc fts: real file-tree walk over opendir/readdir/stat.
 * Preorder traversal with an explicit directory stack; each fts_read
 * returns &f->cur (live until the next call). Cycle detection via a
 * (dev,ino) ancestry list. FTS_LOGICAL follows symlinks via stat,
 * otherwise lstat. fts_children snapshots the current directory into
 * a heap array. No stubs. */
#include <fts.h>
#include <dirent.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include "fts_core.h"
#include "fts_open.h"
#include "fts_read.h"
#include "fts_children.h"
