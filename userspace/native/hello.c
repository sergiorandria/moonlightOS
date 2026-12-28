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
 *   5. open/read/write/close reach the stage-1 descriptor table, and getcwd
 *      answers for the one directory that exists. There is no filesystem
 *      behind them yet - /dev/null and /dev/zero are the whole namespace -
 *      but the calls are the ones a real program makes.
 *
 * Build (userspace/Makefile does this): 
 *   zig cc -target riscv64-linux-musl -static-pie -O2 -fPIE -s \
 *          -o build/native.elf native/hello.c
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/random.h>

#define SAY(s) write(1, s, sizeof(s) - 1)

volatile sig_atomic_t got_usr1 = 0;
static void usr1_handler(int sig)
{
    (void)sig;
    got_usr1 = 1;
}

volatile sig_atomic_t got_usr2 = 0;
static void usr2_handler(int sig)
{
    (void)sig;
    got_usr2 = 1;
}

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

    /* Descriptors. Stage 1 has no filesystem, but it does have a descriptor
     * table and two devices, so this exercises the whole path a program
     * takes - openat -> slot -> write/read -> close - and getcwd names the
     * one directory that exists. Every call here is an ordinary POSIX one cut
     * from the musl headers, not a MoonlightOS extension. */
    {
        char cwd[64];
        unsigned char zeros[4] = {0xFF, 0xFF, 0xFF, 0xFF};
        int fd = open("/dev/null", O_WRONLY);
        ssize_t w = (fd >= 0) ? write(fd, "x", 1) : -1;
        printf("NATIVE: devnull fd=%d wrote=%d\n", fd, (int)w);
        if (fd >= 0)
            close(fd);
        fd = open("/dev/zero", O_RDONLY);
        w = (fd >= 0) ? read(fd, zeros, sizeof zeros) : -1;
        printf("NATIVE: devzero read=%d zero=%d\n", (int)w, (int)zeros[0]);
        if (fd >= 0)
            close(fd);
        printf("NATIVE: cwd=%s\n", getcwd(cwd, sizeof cwd) ? cwd : "(failed)");
    }

    /* Signals: a real handler is invoked via a kernel-built frame
     * (raise -> delivery at the tgkill boundary -> handler -> rt_sigreturn),
     * SIG_IGN disposition is stored kernel-side and honoured at delivery
     * (SIGTERM must not kill us), SIGCONT is a no-op while running. */
    {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = SIG_IGN;
        if (sigaction(SIGTERM, &sa, NULL) == 0 && raise(SIGTERM) == 0)
            printf("NATIVE: sigterm ignored\n");
        else
            printf("NATIVE: sigterm FAIL\n");
        if (raise(SIGCONT) == 0)
            printf("NATIVE: sigcont ok\n");
    }
    {
        extern volatile sig_atomic_t got_usr1;
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = usr1_handler;
        if (sigaction(SIGUSR1, &sa, NULL) == 0 && raise(SIGUSR1) == 0 && got_usr1) {
            const char m[] = "NATIVE: handler ok\n";
            (void)!write(1, m, sizeof(m) - 1);
        } else {
            printf("NATIVE: handler FAIL\n");
        }
    }

    /* rt_sigtimedwait: a blocked signal stays pending (handler NOT run),
     * sigtimedwait dequeues it synchronously with a siginfo, and an empty
     * zero-timeout wait is -EAGAIN. */
    {
        struct sigaction sa;
        sigset_t set;
        struct timespec ts = {0, 0};
        siginfo_t info;
        int r;
        memset(&sa, 0, sizeof(sa));
        sa.sa_handler = usr2_handler;
        sigemptyset(&set);
        sigaddset(&set, SIGUSR2);
        memset(&info, 0, sizeof(info));
        if (sigaction(SIGUSR2, &sa, NULL) == 0 &&
            sigprocmask(SIG_BLOCK, &set, NULL) == 0 && raise(SIGUSR2) == 0 &&
            !got_usr2)
        {
            r = sigtimedwait(&set, &info, &ts);
            int r2 = sigtimedwait(&set, &info, &ts);
            if (r == SIGUSR2 && info.si_signo == SIGUSR2 && !got_usr2 &&
                ((r2 == -1 && errno == EAGAIN) || r2 == -EAGAIN))
                printf("NATIVE: sigtimedwait ok\n");
            else
                printf("NATIVE: sigtimedwait FAIL r=%d r2=%d signo=%d got=%d\n",
                       r, r2, info.si_signo, (int)got_usr2);
        }
        else
            printf("NATIVE: sigtimedwait FAIL (setup)\n");
        sigprocmask(SIG_UNBLOCK, &set, NULL);
    }

    /* getrandom: kernel translator proxies vault ENTROPY_REQ blocks
     * (resumable park/wake at the syscall boundary). */
    {
        unsigned char rb[48];
        ssize_t r = getrandom(rb, sizeof(rb), 0);
        int nonzero = 0;
        unsigned long k;
        for (k = 0; k < sizeof(rb); k++)
            if (rb[k] != 0)
                nonzero = 1;
        if (r == (ssize_t)sizeof(rb) && nonzero)
            printf("NATIVE: getrandom ok\n");
        else
            printf("NATIVE: getrandom FAIL r=%d\n", (int)r);
    }

    /* stdio flushes on exit; exit(2) is translated to a dead thread. */
    SAY("NATIVE: done\n");
    return 0;
}