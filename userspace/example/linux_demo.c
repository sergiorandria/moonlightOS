/* linux_demo - Linux-compatible application for MoonlightOS.
 *
 * Uses ONLY the Moonlight C library (<stdio.h>, <stdlib.h>, ...) with
 * Linux rv64 syscall numbers underneath. The same main() builds two ways:
 *  - standalone ELF (userspace/build/linux_demo.elf, _start -> main), and
 *  - in-kernel thread (linux_demo_main, spawned by boot.c like the
 *    servers; exit() parks the thread via the exit syscall).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <ctype.h>
#include <time.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/utsname.h>


#include "linux_demo_state.h"

int main(void) {
    printf("[LINUX-DEMO] MoonlightOS Linux-compatible app\n");

#include "linux_demo_identity.h"

#include "linux_demo_time.h"

#include "linux_demo_heap.h"

#include "linux_demo_mmap.h"

#include "linux_demo_files.h"

#include "linux_demo_libc.h"

#include "linux_demo_paths.h"


    printf("[LINUX-DEMO] ALL PASS\n");
    return 0;
}

#include "linux_demo_thread.h"
