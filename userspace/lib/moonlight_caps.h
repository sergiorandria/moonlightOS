/*
 * moonlight_caps.h - RISC-V retype, cnode-copy and generic invoke stubs.
 *
 * Verbatim split from moonlight.c; included only by moonlight.c
 * in the relevant RISC-V or host-sim branch. Not standalone:
 * shares syscall helpers defined in earlier unity headers.
 */
#ifndef LIB_MOONLIGHT_CAPS_H
#define LIB_MOONLIGHT_CAPS_H

int moonlight_retype(uint32_t untyped_cptr, uint32_t type, size_t size, uint32_t dest_cptr)
{
    /* V1 Untyped-retype has no V2 equivalent: PT_ALLOC mints a zeroed frame
     * cap for the caller (the V2 way to acquire memory). type/size select
     * nothing; dest slot is the caller's to manage. Only used by
     * host-linked code; no shipping ELF calls this. */
    register long r_a0 asm("a0") = MOONLIGHT_INV_PT_ALLOC;
    register long r_a1 asm("a1") = 0;
    register long r_a2 asm("a2") = 0;
    register long r_a3 asm("a3") = 0;
    register long r_a7 asm("a7") = MOONLIGHT_SYS_INVOKE;
    (void)untyped_cptr;
    (void)type;
    (void)size;
    (void)dest_cptr;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a7) : "memory");
    return (int)r_a0;
}

int moonlight_cnode_copy(uint32_t dst, uint32_t src, uint32_t rights)
{
    /* V2 MINT (op 1): v2_mint(st, caller, src=a1, rights=a2, dst=a3). */
    register long r_a0 asm("a0") = MOONLIGHT_INV_MINT;
    register long r_a1 asm("a1") = (long)src;
    register long r_a2 asm("a2") = (long)rights;
    register long r_a3 asm("a3") = (long)dst;
    register long r_a7 asm("a7") = MOONLIGHT_SYS_INVOKE;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a7) : "memory");
    return (int)r_a0;
}

long moonlight_invoke(uint32_t op, long a1, long a2, long a3)
{
    /* V2_INVOKE(op, a1, a2, a3): the capability ops whose arguments are all
     * words - GRANT(src, dst_tid, dst_slot), MAP(slot, vpn), UNMAP(vpn),
     * REVOKE(slot), PT_ALLOC. Same register convention as the wrappers above,
     * with four live arguments, so a client can move a frame between
     * compartments (the net socket RPC's payload path needs exactly that). */
    register long r_a0 asm("a0") = (long)op;
    register long r_a1 asm("a1") = a1;
    register long r_a2 asm("a2") = a2;
    register long r_a3 asm("a3") = a3;
    register long r_a7 asm("a7") = MOONLIGHT_SYS_INVOKE;
    asm volatile("ecall" : "+r"(r_a0) : "r"(r_a1), "r"(r_a2), "r"(r_a3), "r"(r_a7) : "memory");
    return r_a0;
}

#endif /* LIB_MOONLIGHT_CAPS_H */
