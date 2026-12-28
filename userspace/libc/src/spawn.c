/* libc spawn: posix_spawn over vfork + execve + file actions.
 * The child applies fd actions (open/close/dup2) then execs; on exec
 * failure it exits 127 (POSIX). The parent waits nothing (async). */
#include <spawn.h>
#include <unistd.h>
#include <stdlib.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <sys/wait.h>
#include <bits/ml_sys.h>

long __ml_ret(long r);

#include "spawn_attr.h"

#include "spawn_file_actions.h"

#include "spawn_posix_spawn.h"

#include "spawn_posix_spawnp.h"
