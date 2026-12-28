/*
 * linux_demo_identity.h - identity and uname checks.
 *
 * Verbatim split from linux_demo.c; included only inside main in linux_demo.c. The #line directive preserves CHECK line numbers.
 */
#ifndef LINUX_DEMO_IDENTITY_H
#define LINUX_DEMO_IDENTITY_H
#line 35
    /* identity */
    {
        struct utsname uts;
        CHECK(getpid() > 0 || getpid() == 0, "getpid runs");
        CHECK(uname(&uts) == 0, "uname ok");
#ifdef MOONLIGHT_HOST_X86_64
        CHECK(strcmp(uts.machine, "x86_64") == 0, "machine x86_64");
#else
        CHECK(strcmp(uts.machine, "riscv64") == 0, "machine riscv64");
#endif
        printf("[LINUX-DEMO] pid=%d machine=%s\n", getpid(), uts.machine);
    }

#endif /* LINUX_DEMO_IDENTITY_H */
