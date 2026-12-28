/*
 * kboot_services.h - initial runnable threads and service spawns.
 *
 * Verbatim split from kboot.c; included only inside kboot in kboot.c.
 */
#ifndef KBOOT_SERVICES_H
#define KBOOT_SERVICES_H

    /* Thread 0: compositor client demo. It sends WM calls to the display
     * server and blocks on the reply, so it cannot spin; it stays parked
     * only after its demo completes. */
    threads[0].regs[2] = u_sp[0];
    threads[0].sepc = (uint64_t)user_a_main;
    threads[0].state = T_RUNNABLE;
    threads[1].regs[2] = u_sp[1];
    threads[1].sepc = (uint64_t)user_b_main;
    threads[1].state = T_RUNNABLE;
    threads[2].regs[2] = u_sp[2];
    threads[2].sepc = (uint64_t)mem_server_main;
    threads[2].state = T_RUNNABLE;
    /* Thread 7 is the scratch slot: it keeps the in-kernel capability demo
     * (CAP/OK/DU/NP markers) that thread 3 ran before the S2 brokers took
     * threads 3-4 (and the S3 packet plane takes threads 5-6). */
    threads[7].regs[2] = u_sp[7];
    threads[7].sepc = (uint64_t)test_cap_thread;
    threads[7].state = T_RUNNABLE;
    /* Capture every spawn result: the services-up marker below is printed
     * ONLY if all seven succeed. The return values used to be discarded, so
     * "Services: ... up" claimed success even when a spawn had failed. */
    int sp_mem = elf_loader_spawn("mem_server", 0, 2, "FAIL; stub");
    int sp_shell = elf_loader_spawn("shell", 1, 1, "FAIL; parked");
    int sp_console = elf_loader_spawn("console", 3, 3, "FAIL; parked");
    int sp_tty = elf_loader_spawn("tty", 4, 4, "FAIL; parked");
    int sp_vault = elf_loader_spawn("vault", 8, 8, "FAIL or missing; parked");
    int sp_cryptblk = elf_loader_spawn("cryptblk", 9, 9, "FAIL or missing; parked");
    int sp_gui = elf_loader_spawn("gui", 10, 10, "FAIL; parked");
    /* Network compartment: owns the virtio-net transport (R1.2 leaf) and both
     * DMA queues through the kernel window; the shell reaches it over ep 6.
     * Same qube 0 as the other non-quarantined services, so the IPC gate needs
     * no QX grant. */
    int sp_net = elf_loader_spawn("net", 6, 6, "FAIL; parked");
    int services_up = sp_mem && sp_shell && sp_console && sp_tty && sp_vault && sp_cryptblk && sp_gui && sp_net;

#endif /* KBOOT_SERVICES_H */
