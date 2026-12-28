/* libc proc: processes, pipes, dup, wait, spawn over the Linux
 * personality. One TCB = one process; fork/clone share the single
 * address space (nommu semantics: fork copies a 16KB stack window,
 * clone uses the caller-supplied stack). execve loads user ELFs from
 * the VFS. system() forks + execs sh with a 127 fallback when no
 * shell image exists (POSIX behavior). */
#include <unistd.h>
#include <stdlib.h>
#include <fcntl.h>
#include <errno.h>
#include <stdarg.h>
#include <string.h>
#include <limits.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <spawn.h>
#include <bits/ml_sys.h>
#include "proc_signal.h"
#include "proc_exec.h"
#include "proc_fd.h"
#include "proc_wait.h"
#include "proc_session.h"
#include "proc_misc.h"
