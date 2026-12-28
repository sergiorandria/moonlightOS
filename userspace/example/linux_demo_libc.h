/*
 * linux_demo_libc.h - printf formats, ctype and numeric parsing checks.
 *
 * Verbatim split from linux_demo.c; included only inside main in linux_demo.c. The #line directive preserves CHECK line numbers.
 */
#ifndef LINUX_DEMO_LIBC_H
#define LINUX_DEMO_LIBC_H
#line 155
    /* printf formats + ctype + strtol */
    {
        char b[64];
        CHECK(snprintf(b, sizeof(b), "%d/%u/%x/%s/%c/%p", -42, 42u,
                       0xabcd, "s", 'q', (void *)0x1000) > 0,
              "snprintf");
        CHECK(strcmp(b, "-42/42/abcd/s/q/0x1000") == 0, "formats");
        CHECK(isalpha('a') && isdigit('7') && !isalnum('!'), "ctype");
        CHECK(tolower('A') == 'a' && toupper('z') == 'Z', "case");
        CHECK(strtol("0xff", 0, 0) == 255, "strtol hex");
        CHECK(strtol("077", 0, 0) == 63, "strtol oct");
        CHECK(atoi("-19") == -19, "atoi");
        printf("[LINUX-DEMO] libc ok: %s\n", b);
    }

#endif /* LINUX_DEMO_LIBC_H */
