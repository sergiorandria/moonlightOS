/*
 * linux_demo_paths.h - absolute-path flattening and getcwd checks.
 *
 * Verbatim split from linux_demo.c; included only inside main in linux_demo.c. The #line directive preserves CHECK line numbers.
 */
#ifndef LINUX_DEMO_PATHS_H
#define LINUX_DEMO_PATHS_H
#line 170
    /* Absolute paths land flat on MoonlightOS; a native Linux host keeps
     * its real filesystem semantics, so use a cwd-relative probe there. */
    {
#ifdef MOONLIGHT_HOST_X86_64
        char cwd[256];
        int fd = open("abs.txt", O_CREAT | O_RDWR, 0644);
        CHECK(fd >= 0, "abs open flat");
        if (fd >= 0) {
            CHECK(write(fd, "A", 1) == 1, "abs write");
            close(fd);
            CHECK(unlink("abs.txt") == 0, "abs unlink flat");
        }
        CHECK(getcwd(cwd, sizeof(cwd)) != 0 && cwd[0] == '/',
              "getcwd absolute");
#else
        char cwd[8];
        int fd = open("/tmp/abs.txt", O_CREAT | O_RDWR, 0644);
        CHECK(fd >= 0, "abs open flat");
        if (fd >= 0) {
            CHECK(write(fd, "A", 1) == 1, "abs write");
            close(fd);
            CHECK(unlink("abs.txt") == 0, "abs unlink flat");
        }
        CHECK(getcwd(cwd, sizeof(cwd)) != 0 && strcmp(cwd, "/") == 0,
              "getcwd /");
#endif
    }

#endif /* LINUX_DEMO_PATHS_H */
