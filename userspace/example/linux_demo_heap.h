/*
 * linux_demo_heap.h - heap allocation, sorting and strdup checks.
 *
 * Verbatim split from linux_demo.c; included only inside main in linux_demo.c. The #line directive preserves CHECK line numbers.
 */
#ifndef LINUX_DEMO_HEAP_H
#define LINUX_DEMO_HEAP_H
#line 59
    /* heap: malloc/free/calloc/realloc/qsort/strdup */
    {
        char *p = malloc(100);
        char *q;
        int *arr, i, sorted = 1;
        CHECK(p != 0, "malloc 100");
        strcpy(p, "heap-ok");
        CHECK(strcmp(p, "heap-ok") == 0, "heap usable");
        free(p);
        q = calloc(1, 64);
        CHECK(q != 0 && q[0] == 0 && q[63] == 0, "calloc zeroed");
        q = realloc(q, 4096);
        CHECK(q != 0, "realloc grow");
        memset(q, 0xAB, 4096);
        free(q);
        arr = malloc(50 * sizeof(int));
        CHECK(arr != 0, "malloc arr");
        srand(42);
        for (i = 0; i < 50; i++) arr[i] = rand() % 1000;
        qsort(arr, 50, sizeof(int), cmp_int);
        for (i = 1; i < 50; i++)
            if (arr[i - 1] > arr[i]) sorted = 0;
        CHECK(sorted, "qsort sorted");
        free(arr);
        {
            char *d = strdup("dup");
            CHECK(d != 0 && strcmp(d, "dup") == 0, "strdup");
            free(d);
        }
        printf("[LINUX-DEMO] heap ok\n");
    }

#endif /* LINUX_DEMO_HEAP_H */
