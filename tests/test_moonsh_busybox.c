/*
 * test_moonsh_busybox.c - Comprehensive test suite for moonsh BusyBox applets
 */

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static char test_out[8192];
static int test_out_len = 0;

void shell_platform_write(const char *s, int len)
{
    for (int i = 0; i < len; i++)
    {
        if (test_out_len < (int)sizeof(test_out) - 1)
        {
            test_out[test_out_len++] = s[i];
        }
    }
    test_out[test_out_len] = '\0';
}

int moonlight_putc(char c)
{
    shell_platform_write(&c, 1);
    return (int)(unsigned char)c;
}

int moonlight_yield(void)
{
    return 0;
}

#include "../userspace/sh/shell_core.h"

static void reset_buf(void)
{
    test_out_len = 0;
    test_out[0] = '\0';
}

static void run_check(const char *cmd, const char *expected)
{
    reset_buf();
    shell_exec_line(cmd);
    if (!strstr(test_out, expected))
    {
        printf("FAIL: cmd='%s' expected '%s' got '%s'\n", cmd, expected, test_out);
        fflush(stdout);
        assert(0);
    }
    printf("PASS: '%s' -> contains '%s'\n", cmd, expected);
    fflush(stdout);
}

static void run_exact(const char *cmd, const char *expected)
{
    reset_buf();
    shell_exec_line(cmd);
    if (strcmp(test_out, expected) != 0)
    {
        printf("FAIL: cmd='%s' expected exact '%s' got '%s'\n", cmd, expected, test_out);
        fflush(stdout);
        assert(0);
    }
    printf("PASS: '%s' -> exact '%s'\n", cmd, expected);
    fflush(stdout);
}

int main(void)
{
    setbuf(stdout, NULL);
    printf("=== Testing moonsh BusyBox Suite ===\n");
    shell_test_reset();

    /* 1. Core Builtins */
    run_check("help", "moonsh builtins:");
    run_check("help", "busybox");
    run_check("help echo", "echo [-n]");
    run_check("help calc", "integer arithmetic");
    run_check("busybox", "BusyBox multi-call applets in /bin");
    run_exact("echo hello world", "hello world\n");
    run_exact("echo -n hello", "hello");
    run_exact("echo -e hello\\tworld\\n", "hello\tworld\n\n");
    run_check("pwd", "/");
    run_check("clear", "\x1b[2J");
    run_check("yield", "yielded OK");
    run_exact("true", "");
    run_exact("false", "");
    /* Linux-style: every utility is also a file, so `which` reports the
     * /bin path instead of a private "shell builtin" tag. */
    run_check("which echo", "/bin/echo");
    run_check("which sort", "/bin/sort");
    run_check("which nosuchcmd", "not found");
    run_check("help printf", "formatted print");
    run_check("help sort", "sort lines");
    run_check("help reboot", "SBI SRST");
    /* No strong power hook in the host sim: builtins must print the fallback
     * rather than call through a NULL hook (moved from the retired test_shell.c). */
    run_check("poweroff", "poweroff: no kernel power hook");
    run_check("reboot", "reboot: no kernel power hook");
    /* No process-control or priority syscall exists in the V2 UABI. The
     * builtins say so and fail (status 1) instead of reporting success for
     * work that never happened (production-readiness P4). */
    run_check("kill 5", "kill: unsupported by the V2 UABI");
    run_exact("echo $?", "1\n");
    run_check("kill -STOP 5", "kill: unsupported by the V2 UABI");
    run_check("nice 5 10", "nice: unsupported by the V2 UABI");
    run_exact("echo $?", "1\n");
    /* sigtest's raw signal ecalls exist only in the riscv build; the
     * host-sim shell must refuse loudly (proves the builtin is wired). */
    run_check("sigtest", "sigtest: native signal syscalls unavailable in this build");
    run_exact("echo $?", "1\n");

    /* 2. Math & Expressions */
    run_exact("calc 2 + 2", "4\n");
    run_exact("calc 10 + 20 * 3", "70\n");
    run_exact("calc (10 + 20) * 3", "90\n");
    run_exact("calc 100 / 4 - 5", "20\n");
    run_exact("calc 1 << 8", "256\n");
    run_exact("calc 0xFF & 0x0F", "15\n");
    run_exact("calc \"0x10 | 0x01\"", "17\n");
    run_exact("calc 10 % 3", "1\n");
    run_exact("calc 5 == 5", "1\n");
    run_exact("calc 5 != 5", "0\n");
    run_exact("seq 1 4", "1\n2\n3\n4\n");
    run_exact("seq 2 2 8", "2\n4\n6\n8\n");

    /* 3. Base64 & CRC32 */
    run_exact("echo hello | base64", "aGVsbG8K\n");
    run_exact("echo aGVsbG8K | base64 -d", "hello\n\n");
    run_check("echo 123456789 | crc32", "  10\n");

    /* 4. VFS & File Operations */
    run_check("ls", "etc/");
    run_check("ls", "proc/");
    run_check("ls -l /etc", "os-release");
    run_check("cat /etc/version", "0.3.0");
    run_check("cat -n /etc/hostname", "     1\tmoonlight");
    run_check("cat /readme.txt", "MoonlightOS Production Shell");
    run_check("stat /etc/os-release", "Regular File");

    /* File creation, write, read */
    shell_exec_line("touch /test.txt");
    run_check("ls /", "test.txt");
    shell_exec_line("write /test.txt my test file content");
    run_check("cat /test.txt", "my test file content");
    shell_exec_line("cp /test.txt /copy.txt");
    run_check("cat /copy.txt", "my test file content");
    shell_exec_line("mv /copy.txt /moved.txt");
    run_check("cat /moved.txt", "my test file content");
    shell_exec_line("rm /moved.txt");
    run_check("cat /moved.txt", "No such file or directory");

    /* Directories */
    shell_exec_line("mkdir /my_dir");
    run_check("ls /", "my_dir/");
    shell_exec_line("cd /my_dir");
    run_check("pwd", "/my_dir");
    shell_exec_line("touch file_in_dir.txt");
    run_check("ls", "file_in_dir.txt");
    shell_exec_line("cd ..");
    run_check("pwd", "/");

    /* Task 2: uniform BusyBox error text + exit codes */
    run_check("ls /nope", "ls: cannot access '/nope'");
    shell_exec_line("ls /nope");
    run_check("echo $?", "1");
    run_check("cat /nope", "cat: /nope: No such file or directory");
    run_check("ls -z /", "invalid option");
    shell_exec_line("ls -z /");
    run_check("echo $?", "2");

    /* Task 3: ls busybox compat (coreutils/ls.c) */
    run_check("ls -A /", "etc/");
    run_exact("ls -d /etc", "/etc\n");
    run_check("ls -1 /etc", "os-release");
    run_check("ls /etc /nope", "os-release");
    shell_exec_line("ls /etc /nope");
    run_check("echo $?", "1");
    run_check("ls -R /", "etc/");
    run_check("ls -R /", "/etc:");
    run_exact("ls -dR /etc", "/etc\n");

    /* ls sorting (coreutils/ls.c sortcmp: name default, -r/-S/-t) */
    shell_exec_line("mkdir /sortt");
    shell_exec_line("touch /sortt/zebra.txt");
    shell_exec_line("touch /sortt/apple.txt");
    shell_exec_line("touch /sortt/mango.txt");
    run_exact("ls /sortt", "apple.txt\nmango.txt\nzebra.txt\n");
    run_exact("ls -r /sortt", "zebra.txt\nmango.txt\napple.txt\n");
    shell_exec_line("write /sortt/zebra.txt 1234567890");
    shell_exec_line("write /sortt/apple.txt 12");
    run_exact("ls -S /sortt", "zebra.txt\napple.txt\nmango.txt\n");
    shell_exec_line("rm -r /sortt");

    /* Task 4: cat busybox compat (coreutils/cat.c: catv/numbering/open_or_warn_stdin) */
    run_exact("echo -e \"a\\n\\nb\" | cat -b", "     1\ta\n\n     2\tb\n");
    run_exact("echo -e \"a\\n\\nb\" | cat -n", "     1\ta\n     2\t\n     3\tb\n");
    run_exact("echo -e \"a\\n\\n\\nb\" | cat -s", "a\n\nb\n");
    run_exact("echo -e \"a\\nb\" | cat -E", "a$\nb$\n");
    run_exact("echo -e \"a\\n\\nb\" | cat -bn", "     1\ta\n\n     2\tb\n");
    run_exact("echo -e \"a\\n\\n\\nb\" | cat -sn", "     1\ta\n     2\t\n     3\tb\n");
    run_exact("echo -e \"hi\" | cat", "hi\n");
    run_exact("echo -e \"hi\" | cat -", "hi\n");
    run_check("cat /etc/version /nope", "0.3.0");
    shell_exec_line("cat /etc/version /nope");
    run_check("echo $?", "1");

    /* Head & Tail & WC */
    run_check("head -n 2 /etc/os-release", "NAME=\"MoonlightOS\"");
    run_check("tail -n 2 /etc/os-release", "ARCH=\"riscv64\"");
    run_check("wc -l /etc/os-release", "6");

    /* Task 5: head/tail/wc busybox compat (head.c/tail.c/wc.c: -n/-c, +n, total) */
    run_exact("seq 1 5 | head -c 3", "1\n2");
    run_exact("seq 1 5 | head -n 2", "1\n2\n");
    run_exact("seq 1 5 | tail -n 2", "4\n5\n");
    run_exact("seq 1 5 | tail -c 4", "4\n5\n");
    run_exact("seq 1 5 | tail -n +3", "3\n4\n5\n");
    run_exact("seq 1 10 | tail -n +8", "8\n9\n10\n");
    run_exact("seq 1 5 | tail +2", "2\n3\n4\n5\n");
    run_exact("echo -e \"hi\" | head -", "hi\n");
    run_exact("echo -e \"hi\" | tail -", "hi\n");
    run_exact("echo hi | wc -c", "3\n");
    run_exact("echo abcdef | wc -L", "6\n");
    run_exact("wc /etc/version /etc/hostname",
              "1 1 6 /etc/version\n1 1 10 /etc/hostname\n2 2 16 total\n");
    run_check("wc /etc/version /etc/hostname", "total");
    run_check("wc /nope /etc/version", "1 1 6 /etc/version");
    shell_exec_line("wc /etc/version /nope");
    run_check("echo $?", "1");
    run_check("head -z", "invalid option");
    shell_exec_line("head -z");
    run_check("echo $?", "2");
    run_exact("head -n 1 /etc/version /etc/hostname",
              "==> /etc/version <==\n0.3.0\n\n==> /etc/hostname <==\nmoonlight\n");

    /* Task 6: touch/cp/mv/rm/mkdir/rmdir/stat/find/tee (BusyBox 1_36_stable
       cp.c/mv.c/rm.c/mkdir.c/touch.c/stat.c/findutils/find.c/tee.c) */
    shell_exec_line("mkdir -p /a/b/c");
    run_check("ls /a/b", "c/");
    shell_exec_line("touch -c /nope");
    run_check("echo $?", "0");
    run_check("cat /nope", "No such file or directory");
    shell_exec_line("touch /t6.txt");
    run_check("ls /", "t6.txt");
    run_exact("stat -c %n /t6.txt", "/t6.txt");
    run_exact("stat -c %s /etc/version", "6");
    run_exact("stat -c %n:%s /t6.txt", "/t6.txt:0");
    run_exact("stat -c %F /etc", "directory");
    run_exact("stat -c %F /etc/version", "regular file");
    shell_exec_line("stat /nope");
    run_check("echo $?", "1");
    shell_exec_line("write /t6src.txt hello6");
    shell_exec_line("cp /t6src.txt /t6dst.txt");
    run_check("cat /t6dst.txt", "hello6");
    shell_exec_line("rm /t6dst.txt");
    shell_exec_line("cp -r /a /a2");
    run_check("ls /a2/b", "c/");
    shell_exec_line("rm -r /a2");
    shell_exec_line("rm -r /a");
    shell_exec_line("write /t6a.txt AAA");
    shell_exec_line("write /t6b.txt BBB");
    shell_exec_line("cp -i /t6a.txt /t6b.txt");
    run_check("cat /t6b.txt", "BBB");
    shell_exec_line("cp -f /t6a.txt /t6b.txt");
    run_check("cat /t6b.txt", "AAA");
    shell_exec_line("rm /t6a.txt /t6b.txt");
    shell_exec_line("write /t6m1.txt M1");
    shell_exec_line("write /t6m2.txt M2");
    shell_exec_line("mv -i /t6m1.txt /t6m2.txt");
    run_check("cat /t6m2.txt", "M2");
    run_check("cat /t6m1.txt", "M1");
    shell_exec_line("mv -f /t6m1.txt /t6m2.txt");
    run_check("cat /t6m2.txt", "M1");
    run_check("cat /t6m1.txt", "No such file or directory");
    shell_exec_line("rm /t6m2.txt");
    shell_exec_line("mkdir /t6d");
    shell_exec_line("touch /t6d/f");
    shell_exec_line("rm /t6d");
    run_check("echo $?", "1");
    shell_exec_line("rm -r /t6d");
    run_check("ls /t6d", "cannot access");
    shell_exec_line("touch /t6i.txt");
    shell_exec_line("rm -i /t6i.txt");
    run_check("ls /", "t6i.txt");
    shell_exec_line("rm -f /t6i.txt");
    run_check("cat /t6i.txt", "No such file or directory");
    shell_exec_line("rm -f /nope2");
    run_check("echo $?", "0");
    shell_exec_line("cp /nope /x");
    run_check("echo $?", "1");
    run_check("cp /nope /x", "cp: cannot stat '/nope'");
    shell_exec_line("mkdir -p /t6p/x/y");
    run_check("ls /t6p/x", "y/");
    shell_exec_line("rmdir -p /t6p/x/y");
    run_check("ls /t6p", "cannot access");
    shell_exec_line("mkdir -p /etc");
    run_check("echo $?", "0");
    run_exact("mkdir /t_fix", "");
    run_check("echo $?", "0");
    shell_exec_line("rmdir /t_fix");
    run_check("find /etc -name os*", "os-release");
    run_check("find /etc -type f -name hostname", "hostname");
    run_check("find / -maxdepth 1 -name etc", "/etc");
    shell_exec_line("echo one | tee /t6t.txt");
    run_check("cat /t6t.txt", "one");
    shell_exec_line("echo two | tee -a /t6t.txt");
    run_check("cat /t6t.txt", "one");
    run_check("cat /t6t.txt", "two");
    run_check("cp -z a b", "invalid option");
    shell_exec_line("cp -z a b");
    run_check("echo $?", "2");
    shell_exec_line("rm /t6.txt /t6src.txt /t6t.txt");

    /* 5. Dynamic Procfs */
    run_check("cat /proc/version", "MoonlightOS version 0.3.0");
    run_check("cat /proc/meminfo", "MemTotal:");
    run_check("cat /proc/cpuinfo", "processor");
    run_check("cat /proc/threads", "moonsh");
    run_check("cat /proc/mounts", "rootfs / ramfs");

    /* 6. Redirection & Pipes */
    shell_exec_line("echo \"redirected string\" > /output.txt");
    run_check("cat /output.txt", "redirected string");
    shell_exec_line("echo \"second line\" >> /output.txt");
    run_check("cat /output.txt", "second line");
    run_check("wc -l /output.txt", "2");

    /* Pipes */
    run_exact("cat /etc/version | grep 0.3.0", "0.3.0\n");
    run_check("cat /etc/os-release | grep ID=", "ID=\"moonlight\"");
    run_exact("echo \"foo bar baz\" | wc -w", "3\n");
    run_exact("seq 1 10 | head -n 3", "1\n2\n3\n");

    /* Chained pipes (a | b | c ...): N-segment left-to-right threading */
    run_exact("echo hello | cat | wc -c", "6\n");
    run_exact("seq 1 10 | head -n 3 | wc -l", "3\n");
    run_exact("seq 1 10 | head -n 5 | tail -n 2 | wc -l", "2\n");

    /* 7. Variables & Expansion */
    shell_exec_line("export MY_VAR=MoonlightRock");
    run_check("echo $MY_VAR", "MoonlightRock");
    run_check("echo $USER", "root");
    run_check("echo $HOSTNAME", "moonlight");
    run_check("echo $ARCH", "riscv64");
    shell_exec_line("unset MY_VAR");
    run_exact("echo $MY_VAR", "\n");

    /* 8. Conditions (test / [) */
    shell_exec_line("test 10 -lt 20");
    run_check("echo $?", "0");
    shell_exec_line("test 10 -gt 20");
    run_check("echo $?", "1");
    shell_exec_line("[ -f /etc/os-release ]");
    run_check("echo $?", "0");
    shell_exec_line("[ -d /etc ]");
    run_check("echo $?", "0");
    shell_exec_line("[ \"apple\" = \"apple\" ]");
    run_check("echo $?", "0");
    shell_exec_line("[ \"apple\" != \"banana\" ]");
    run_check("echo $?", "0");

    /* 9. Aliases */
    shell_exec_line("alias myver=\"cat /etc/version\"");
    run_check("which myver", "aliased to");
    run_check("myver", "0.3.0");
    shell_exec_line("unalias myver");

    /* 10. System Diagnostics */
    run_check("uname", "MoonlightOS");
    run_check("uname -a", "riscv64");
    run_check("uptime", "ticks:");
    /* S4/R4.2: without the kernel SYSINFO hook the engine must report the
     * gap, not invent a process table. */
    run_check("ps", "ps: kernel introspection unavailable");
    run_check("mem", "mem: kernel introspection unavailable");
    run_check("ipc", "Microkernel IPC Registry");
    run_check("dmesg", "MoonlightOS");
    run_check("banner MOON", "#");

    /* 11. Script Execution */

    /* 12. Command Chaining with Semicolons */
    run_exact("echo A; echo B; echo C", "A\nB\nC\n");

    /* 13. Command improvements: printf, $?, per-command expansion, quoting,
     * which, and the previously-missing line filters. */
    run_exact("printf '%s-%d\\n' hi 42", "hi-42\n");
    run_exact("printf '%05d|%x|%X|%c|%%\\n' 42 255 255 A", "00042|ff|FF|A|%\n");
    run_exact("printf '%-6s|\\n' ab", "ab    |\n");
    run_exact("printf 'x\\n'", "x\n");

    /* $? reports the real code (unknown command is 127, not 7). */
    shell_exec_line("nosuchcmd");
    run_exact("echo $?", "127\n");
    /* Variables and $? resolve per command, so one line works. */
    run_exact("true; echo rc=$?", "rc=0\n");
    run_exact("false; echo rc=$?", "rc=1\n");
    run_exact("export NAME=moonsh; echo NAME=$NAME", "NAME=moonsh\n");
    shell_exec_line("unset NAME");
    /* Single quotes suppress expansion; double quotes allow it; \$ escapes. */
    shell_exec_line("export HOME_TEST=/tmp");
    run_exact("echo 'literal $HOME_TEST'", "literal $HOME_TEST\n");
    run_exact("echo \\$HOME_TEST", "$HOME_TEST\n");
    run_exact("echo \"$HOME_TEST ok\"", "/tmp ok\n");
    shell_exec_line("unset HOME_TEST");

    /* sort / uniq / strings. */
    run_exact("printf 'b\\na\\nc\\n' | sort", "a\nb\nc\n");
    run_exact("printf 'b\\na\\nc\\n' | sort -r", "c\nb\na\n");
    run_exact("printf '3\\n10\\n2\\n' | sort -n", "2\n3\n10\n");
    run_exact("printf 'b\\na\\na\\n' | sort -u", "a\nb\n");
    run_exact("printf 'a\\na\\nb\\n' | uniq -c", "      2 a\n      1 b\n");
    run_exact("printf 'a\\na\\nb\\n' | uniq -d", "a\n");
    run_exact("printf 'a\\na\\nb\\n' | uniq -u", "b\n");
    run_check("strings -n 3 /etc/version", "0.3.0");

    /* 14. Help stays in sync with the dispatch table: every builtin has a
     * synopsis, so `help <cmd>` can describe it. */
    {
        int n = 0, bad = 0;
        for (int i = 0; shell_builtins[i].name; i++)
        {
            n++;
            if (!shell_builtins[i].syn || !shell_builtins[i].name[0] ||
                !shell_builtins[i].func)
            {
                printf("FAIL: builtin '%s' missing help/impl\n", shell_builtins[i].name);
                bad = 1;
            }
        }
        if (bad || n < 40)
        {
            printf("FAIL: builtin table incomplete (%d rows)\n", n);
            assert(0);
        }
        printf("PASS: all %d builtins documented\n", n);
    }

    /* 15. /bin is a real directory of executables (shell_binfs.h).
     *
     * Linux philosophy: a utility is a file you can list, stat and name,
     * not a private keyword. Every builtin therefore has a /bin entry, the
     * entries share one multi-call image inode, and a /bin path resolves to
     * the same applet as the bare name. A builtin added without a /bin file
     * would be invisible here, which is the point of deriving the catalog
     * from shell_builtins[] rather than from a second hand-written list. */
    {
        shell_bin_sync();
        int missing = 0, rows = 0, notfile = 0;
        for (int i = 0; shell_builtins[i].name; i++)
        {
            rows++;
            if (!vfs_bin_name_ok(shell_builtins[i].name))
            {
                /* `.` is the POSIX shorthand, not a file name; Linux has no
                 * /bin/. either, so only that spelling may be absent. */
                if (strcmp(shell_builtins[i].name, ".") != 0)
                {
                    printf("FAIL: builtin '%s' is not a legal file name\n", shell_builtins[i].name);
                    missing++;
                }
                notfile++;
                continue;
            }
            if (vfs_bin_lookup(shell_builtins[i].name) < 0)
            {
                printf("FAIL: builtin '%s' has no /bin entry\n", shell_builtins[i].name);
                missing++;
            }
        }
        if (missing)
            assert(0);
        if (notfile != 1)
        {
            printf("FAIL: expected exactly one non-file builtin (.); got %d\n", notfile);
            assert(0);
        }
        if (vfs_bin_count() < 40)
        {
            printf("FAIL: /bin catalog too small (%d)\n", vfs_bin_count());
            assert(0);
        }
        /* Every entry is a hard link to the one image inode. */
        for (int i = 0; i < vfs_bin_count(); i++)
            if (vfs_bin[i].inode != VFS_BIN_INODE)
            {
                printf("FAIL: '%s' does not share the multi-call inode\n", vfs_bin_name(i));
                assert(0);
            }
        printf("PASS: %d builtins all have /bin entries (%d files)\n", rows, vfs_bin_count());
    }

    /* 16. /bin path resolution: one spelling per utility, no surprises. */
    {
        assert(vfs_bin_path("/bin/ls") && strcmp(vfs_bin_path("/bin/ls"), "ls") == 0);
        assert(vfs_bin_path("/bin") == NULL);
        assert(vfs_bin_path("/bin/") == NULL);
        assert(vfs_bin_path("/bin/a/b") == NULL);
        assert(vfs_bin_path("/tmp/ls") == NULL);
        assert(vfs_bin_path("/bin/nosuchapplet") != NULL); /* spelled right, unknown */
        assert(vfs_bin_lookup("/bin/nosuchapplet") < 0);
        /* Registration is idempotent: the table aliases commands (hex/hd/
         * hexdump/xxd share one impl) and a re-sync must not duplicate. */
        int slot = vfs_bin_lookup("echo");
        assert(slot >= 0);
        assert(vfs_bin_register("echo") == slot);
        int n = vfs_bin_count();
        assert(vfs_bin_register("echo") == slot && vfs_bin_count() == n);
        /* Illegal names never enter /bin. */
        assert(vfs_bin_register("a/b") < 0);
        assert(vfs_bin_register(".") < 0);
        assert(vfs_bin_register("") < 0);
        printf("PASS: /bin path resolution + registration rules\n");
    }

    /* 17. /bin is browsable and the entries look executable. */
    {
        run_check("ls /bin", "ls");
        run_check("ls /bin", "hexdump"); /* alias row, own /bin file */
        run_check("ls -l /bin", "-rwxr-xr-x");
        run_check("ls -l /bin/ls", "-rwxr-xr-x");
        run_check("ls -l /bin/ls", "ls\n");
        run_check("stat /bin/ls", "rv64 ELF");
        run_check("stat /bin/ls", "0755");
        if (strstr(test_out, "No such file"))
        {
            printf("FAIL: ls/stat rejected a /bin operand: %s\n", test_out);
            assert(0);
        }
        /* A name that is not in the catalog still fails like Linux. */
        run_check("ls /bin/nosuchapplet", "No such file or directory");
        printf("PASS: /bin listings and metadata\n");
    }

    /* 18. A /bin path runs the same applet as the bare name. */
    {
        run_exact("/bin/echo hi", "hi\n");
        run_exact("./../bin/echo hi", "hi\n"); /* canonicalized, not textual */
        run_exact("busybox echo hi", "hi\n");
        run_check("/bin/which echo", "/bin/echo");
        run_check("/bin/nosuchapplet", "unknown command");
        printf("PASS: /bin paths dispatch their applet\n");
    }

    /* 19. VFS node budget discipline (VFS_MAX_NODES=32): the suite must
     * clean up its scratch dirs (rm -r /sortt etc.) so later tests keep
     * headroom. Baseline image + legitimate leftovers sit near ~23. */
    {
        int vfs_used = 0;
        for (int i = 0; i < VFS_MAX_NODES; i++)
            if (vfs_nodes[i].in_use)
                vfs_used++;
        if (vfs_used > 28)
        {
            printf("FAIL: VFS budget exceeded: %d/32 nodes in use (leaked scratch?)\n", vfs_used);
            assert(0);
        }
        printf("PASS: VFS budget %d/32 nodes\n", vfs_used);
    }

    printf("\n>>> ALL MOONSH BUSYBOX TESTS PASSED SUCCESSFULLY! <<<\n");
    return 0;
}
