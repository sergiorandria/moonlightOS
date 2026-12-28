/*
 * kboot_services.h - initial runnable threads and service spawns.
 *
 * Verbatim split from kboot.c; included only inside kboot in kboot.c.
 */
#ifndef KBOOT_SERVICES_H
#define KBOOT_SERVICES_H

    /* Thread 2 starts on the in-kernel mem_server fallback; the spawn below
     * overwrites its entry with the real mem_server ELF on success. Tids 0
     * and 1 stay parked until their spawns claim them (tid 1 = shell), and
     * tid 7 is the reserved T_DEAD on-demand spawn slot (see kboot_threads.h). */
    threads[2].regs[2] = u_sp[2];
    threads[2].sepc = (uint64_t)mem_server_main;
    threads[2].state = T_RUNNABLE;
    /* Capture every spawn result: the services-up marker below is printed
     * ONLY if all seven succeed. The return values used to be discarded, so
     * "Services: ... up" claimed success even when a spawn had failed. */
    int sp_mem = elf_loader_spawn("mem_server", 0, 2, "FAIL; stub");
    int sp_shell = elf_loader_spawn("shell", 1, 1, "FAIL; parked");
    int sp_console = elf_loader_spawn("console", 3, 20, "FAIL; parked");
    int sp_tty = elf_loader_spawn("tty", 4, 21, "FAIL; parked");
    int sp_vault = elf_loader_spawn("vault", 8, 8, "FAIL or missing; parked");
    int sp_cryptblk = elf_loader_spawn("cryptblk", 9, 9, "FAIL or missing; parked");
    int sp_gui = elf_loader_spawn("gui", 10, 10, "FAIL; parked");
    /* Network compartment: owns the virtio-net transport (R1.2 leaf) and both
     * DMA queues through the kernel window; the shell reaches it over ep 6.
     * Same qube 0 as the other non-quarantined services, so the IPC gate needs
     * no QX grant. */
    int sp_net = elf_loader_spawn("net", 6, 6, "FAIL; parked");
    /* Staged-turned-boot packet plane (initrd 20/21/22 appended so every
     * prior index stays stable): qrexec brokers ASK-gated RPCs, AdminVM
     * answers them (deny-closed until an approval input path exists),
     * firewall audits approved net.send forwards. */
    int sp_qrexec = elf_loader_spawn("qrexec", 20, 3, "FAIL; parked");
    int sp_admin = elf_loader_spawn("adminvm", 21, 4, "FAIL; parked");
    int sp_fw = elf_loader_spawn("firewall", 22, 5, "FAIL; parked");
    int services_up = sp_mem && sp_shell && sp_console && sp_tty && sp_vault && sp_cryptblk && sp_gui && sp_net && sp_qrexec && sp_admin && sp_fw;

#endif /* KBOOT_SERVICES_H */
