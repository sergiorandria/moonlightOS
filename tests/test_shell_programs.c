/* tests/test_shell_programs.c — pins userspace/shell_programs.h to the
 * tools/mkinitrd.sh ELFS order (single source of truth, production
 * microkernel layout):
 *   0 mem_server, 1 moonsh, 2 UNUSED, 3 console, 4 tty, 5-9 UNUSED, 10 gui,
 *   11 native, 12 calc, 13 mines, 14 editor, 15 charmap, 16 solitaire,
 *   17 paint, 18 files, 19 browser.
 * A stale table executes the WRONG image (isolation violation), so any
 * mkinitrd.sh reorder must update shell_programs.h + this test together.
 *
 * Run: gcc -o /tmp/test_shell_programs tests/test_shell_programs.c && /tmp/test_shell_programs
 */
#include <stdio.h>

#include "../userspace/shell_programs.h"

/* Strong initrd TOC for the host test: the header's weak symbols resolve
 * to these, exercising shell_get_program_size()'s real lookup path. */
const uint32_t initrd_num_files = 20;
const initrd_file_entry_t initrd_files[20] = {
    {0, 4096},     /* 0 mem_server */
    {4096, 8192},  /* 1 moonsh */
    {0, 0},        /* 2 UNUSED */
    {12288, 2048}, /* 3 console */
    {14336, 1024}, /* 4 tty */
    {0, 0}, {0, 0}, {0, 0}, {0, 0}, {0, 0}, /* 5..9 UNUSED */
    {15360, 16384}, /* 10 gui */
    {31744, 0},     /* 11 native (optional) */
    {31744, 26624}, /* 12 calc (Calculator app) */
    {58368, 22248}, /* 13 mines (Minesweeper app) */
    {80616, 18248}, /* 14 editor (Text Editor app) */
    {98864, 13848}, /* 15 charmap (Character Map app) */
    {112712, 26552}, /* 16 solitaire (Solitaire app) */
    {139264, 18120}, /* 17 paint (Paint app) */
    {157384, 26592}, /* 18 files (Files app: File System + Trash) */
    {183976, 31464}, /* 19 browser (Browser app) */
};

#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            printf("FAIL line %d: %s\n", __LINE__, #c);                                                                \
            return 1;                                                                                                  \
        }                                                                                                              \
    } while (0)

int main(void)
{
    /* Packed images resolve to their real initrd slots. */
    CHECK(shell_lookup_program("mem_server") == 0);
    CHECK(shell_lookup_program("moonsh") == 1);
    CHECK(shell_lookup_program("console") == 3);
    CHECK(shell_lookup_program("tty") == 4);
    CHECK(shell_lookup_program("gui") == 10);
    CHECK(shell_lookup_program("calc") == 12);
    CHECK(shell_lookup_program("mines") == 13);
    CHECK(shell_lookup_program("editor") == 14);
    CHECK(shell_lookup_program("charmap") == 15);
    CHECK(shell_lookup_program("solitaire") == 16);
    CHECK(shell_lookup_program("paint") == 17);
    CHECK(shell_lookup_program("files") == 18);
    CHECK(shell_lookup_program("browser") == 19);
    /* Unpacked names + UNUSED holes must not resolve (no wrong-image). */
    CHECK(shell_lookup_program("qrexec") == -1);
    CHECK(shell_lookup_program("adminvm") == -1);
    CHECK(shell_lookup_program("firewall") == -1);
    CHECK(shell_lookup_program("net") == -1);
    CHECK(shell_lookup_program("vault") == -1);
    CHECK(shell_lookup_program("cryptblk") == -1);
    CHECK(shell_lookup_program("ls") == -1);
    CHECK(shell_lookup_program("cat") == -1);
    CHECK(shell_lookup_program("echo") == -1);
    CHECK(shell_lookup_program("hello") == -1);
    CHECK(shell_lookup_program("") == -1);
    CHECK(shell_lookup_program("nope") == -1);

    /* Sizes come from the (test-supplied) initrd TOC by packed index. */
    CHECK(shell_get_program_size("mem_server") == 4096);
    CHECK(shell_get_program_size("moonsh") == 8192);
    CHECK(shell_get_program_size("console") == 2048);
    CHECK(shell_get_program_size("tty") == 1024);
    CHECK(shell_get_program_size("gui") == 16384);
    CHECK(shell_get_program_size("calc") == 26624);
    CHECK(shell_get_program_size("mines") == 22248);
    CHECK(shell_get_program_size("editor") == 18248);
    CHECK(shell_get_program_size("charmap") == 13848);
    CHECK(shell_get_program_size("solitaire") == 26552);
    CHECK(shell_get_program_size("paint") == 18120);
    CHECK(shell_get_program_size("files") == 26592);
    CHECK(shell_get_program_size("browser") == 31464);
    CHECK(shell_get_program_size("cat") == 0); /* unpacked */
    CHECK(shell_get_program_size("") == 0);

    printf("shell_programs ok\n");
    return 0;
}
