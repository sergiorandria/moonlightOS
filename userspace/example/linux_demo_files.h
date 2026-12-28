/*
 * linux_demo_files.h - file write, stat, seek, rename and unlink checks.
 *
 * Verbatim split from linux_demo.c; included only inside main in linux_demo.c. The #line directive preserves CHECK line numbers.
 */
#ifndef LINUX_DEMO_FILES_H
#define LINUX_DEMO_FILES_H
#line 108
    /* files: fopen/fwrite/fread/fseek/stat/unlink */
    {
        FILE *f = fopen("demo.txt", "w");
        struct stat st;
        char buf[32];
        CHECK(f != 0, "fopen w");
        CHECK(fwrite("hello-linux", 1, 11, f) == 11, "fwrite");
        CHECK(fclose(f) == 0, "fclose");
        CHECK(stat("demo.txt", &st) == 0, "stat");
        if (st.st_size != 11) {
            printf("[LINUX-DEMO] size=%ld mode=%o blksz=%ld\n",
                   (long)st.st_size, st.st_mode, (long)st.st_blksize);
            return 1;
        }
#ifdef MOONLIGHT_HOST_X86_64
        /* MoonlightOS presents every file as 0644, but a native Linux host
         * applies its own process umask to the 0666 creation mode (e.g.
         * 0027 here yields 0640). Assert the portable property instead of
         * an mode the host legitimately changes: a regular file the owner
         * can read and write. */
        CHECK(S_ISREG(st.st_mode), "stat regular");
        CHECK((st.st_mode & 0600) == 0600, "stat owner rw");
#else
        CHECK((st.st_mode & 0777) == 0644, "stat mode");
#endif
        f = fopen("demo.txt", "r");
        CHECK(f != 0, "fopen r");
        memset(buf, 0, sizeof(buf));
        CHECK(fread(buf, 1, 11, f) == 11, "fread");
        CHECK(memcmp(buf, "hello-linux", 11) == 0, "file bytes");
        CHECK(fseek(f, 6, SEEK_SET) == 0, "fseek");
        CHECK(ftell(f) == 6, "ftell");
        memset(buf, 0, sizeof(buf));
        CHECK(fread(buf, 1, 5, f) == 5, "fread tail");
        CHECK(memcmp(buf, "linux", 5) == 0, "tail bytes");
        CHECK(fclose(f) == 0, "fclose r");
        CHECK(access("demo.txt", 0) == 0, "access F_OK");
        /* N7: rename is one atomic renameat2, not copy-then-truncate. */
        CHECK(rename("demo.txt", "demo-renamed.txt") == 0, "rename");
        CHECK(access("demo.txt", 0) != 0, "rename source gone");
        CHECK(stat("demo-renamed.txt", &st) == 0 && st.st_size == 11,
              "rename dest intact");
        CHECK(unlink("demo-renamed.txt") == 0, "unlink");
        CHECK(access("demo-renamed.txt", 0) != 0, "gone");
        printf("[LINUX-DEMO] files ok\n");
    }

#endif /* LINUX_DEMO_FILES_H */
