/*
 * main_memory.h - brk growth write and read-back check.
 *
 * Verbatim split from linuxdemo/main.c; included only inside linux_main in main.c.
 */
#ifndef LINUXDEMO_MAIN_MEMORY_H
#define LINUXDEMO_MAIN_MEMORY_H

    /* brk(0) reports the break the loader installed; a grow request maps real
     * zeroed frames, so the new page must be writable and read-back correct -
     * a return value alone would not prove the mapping exists (the demo would
     * fault instead, which is the point of writing to both ends of the page). */
    {
        long cur = lin(LIN_SYS_BRK, 0, 0, 0);
        long aligned = (cur + 4095L) & ~4095L;
        long grew = lin(LIN_SYS_BRK, aligned + 4096L, 0, 0);
        volatile char *p = (volatile char *)aligned;
        int ok = 0;
        if (cur != 0 && grew == aligned + 4096L)
        {
            p[0] = 'A';
            p[4095] = 'Z';
            ok = (p[0] == 'A' && p[4095] == 'Z');
        }
        if (ok)
            (void)SAY("LINUX: brk grow ok\n");
        else
            (void)SAY("LINUX: brk grow FAIL\n");
    }

#endif /* LINUXDEMO_MAIN_MEMORY_H */
