/*
 * linux_demo_mmap.h - break, mmap, mprotect and munmap checks.
 *
 * Verbatim split from linux_demo.c; included only inside main in linux_demo.c. The #line directive preserves CHECK line numbers.
 */
#ifndef LINUX_DEMO_MMAP_H
#define LINUX_DEMO_MMAP_H
#line 91
    /* brk/sbrk + mmap */
    {
        long b0 = (long)sbrk(0);
        char *m;
        CHECK(b0 != 0 && b0 != -1, "sbrk base");
        m = mmap(0, 16384, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        CHECK(m != MAP_FAILED, "mmap anon");
        strcpy(m, "mmap-ok");
        CHECK(strcmp(m, "mmap-ok") == 0, "mmap usable");
        /* Exercise protection while the mapping is live; munmap() first
         * would make this an invalid address on a real kernel. */
        CHECK(mprotect(m, 4096, PROT_READ) == 0, "mprotect");
        CHECK(munmap(m, 16384) == 0, "munmap");
        printf("[LINUX-DEMO] mmap ok\n");
    }

#endif /* LINUX_DEMO_MMAP_H */
