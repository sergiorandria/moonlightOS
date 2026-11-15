/* userspace/native/hello.c - an UNMODIFIED Linux program.
 *
 * Everything else under userspace/ is built by this repo's own Makefile
 * against this kernel's headers. This file is not: it is compiled by a Linux
 * cross toolchain (zig cc, target riscv64-linux-musl) against musl, and the
 * only thing that knows about MoonlightOS is the shell command that spawns
 * it. That is the whole claim of the ABI personality - the program is a
 * Linux binary, not a MoonlightOS binary written to look like one.
 *
 * Why static PIE (`-static-pie`): a native rv64 Linux binary is linked with
 * the medlow code model, which can only address the low 2 GiB. This kernel's
 * user window starts at 0x80800000, above that, so the image is loaded at a
 * base the toolchain never saw. A static-PIE image carries its own
 * relocations and applies the base it reads from auxv[AT_PHDR]; an ET_EXEC
 * image would keep absolute link-time addresses in its instructions and
 * break. The kernel refuses to slide an ET_EXEC (kernel/elf.h).
 *
 * What it proves, in order:
 *   1. the kernel built a real Linux startup stack (argv/auxv) - musl's
 *      _start dies before main() without it, and TLS needs AT_PHDR;
 *   2. musl's static-PIE self-relocation ran against that auxv;
 *   3. write(2) and exit(2) reach the console through the translator;
 *   4. malloc works below musl's 128 KiB mmap threshold, which means brk
 *      really grows: musl asks for a heap and writes into it, so a
 *      mapping-less brk return would fault here.
 *
 * Build (userspace/Makefile does this): 
 *   zig cc -target riscv64-linux-musl -static-pie -O2 -fPIE -s \
 *          -o build/native.elf native/hello.c
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define SAY(s) write(1, s, sizeof(s) - 1)

int main(int argc, char **argv)
{
    char *p;

    /* Unbuffered, so the console log shows what happened in the order it
     * happened: this program is evidence, and a buffer that flushes at exit
     * would interleave its own lines with the kernel's syscall diagnostics.
     * It also exercises setvbuf(3) on a real FILE. */
    setvbuf(stdout, NULL, _IONBF, 0);

    SAY("NATIVE: hello from a static musl binary\n");
    /* argv/auxv: without a Linux startup stack this never prints a useful
     * name - musl would have died in __init_libc first. */
    printf("NATIVE: argv0=%s argc=%d\n", argv[0], argc);

    /* The first allocation is the interesting one: musl has no free chunk yet,
     * so it asks the kernel for memory - and what it asks for is an anonymous
     * private mapping of its whole initial arena (~124 KiB), not the 16 KiB
     * requested. That request is what the personality's mmap must honour; a
     * kernel that only answered brk would fail here with malloc()==NULL while
     * every earlier line looked healthy.
     *
     * ONE allocation, on purpose: the address space is a single 64-page window
     * (256 KiB) holding the image (~20 pages), this arena (~31) and the
     * reserved stack (4). A second full arena does not fit, and pretending
     * otherwise would make this test measure the window instead of the ABI.
     */
    p = malloc(16384);
    if (!p)
    {
        SAY("NATIVE: malloc FAIL\n");
        return 2;
    }
    memset(p, 'H', 16383);
    p[16383] = 0;
    printf("NATIVE: heap ok, %zu bytes at %p\n", strlen(p), (void *)p);
    free(p);
    p = NULL;

    /* stdio flushes on exit; exit(2) is translated to a dead thread. */
    SAY("NATIVE: done\n");
    return 0;
}
