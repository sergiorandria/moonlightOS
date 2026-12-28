/*
 * elf_frame.h - overridable frame view and allocated-page record.
 *
 * Verbatim split from elf.c; included only by elf.c in each
 * including single-TU build. Not standalone: shares frame view,
 * page records and loader helpers defined in earlier unity headers.
 */
#ifndef ELF_FRAME_H
#define ELF_FRAME_H

/* Writable view of a pool frame. Kernel: the S-only identity map of the
 * pool (VA == PA). Overridable for the host test. */
#ifndef V2_FRAME_PTR
#define V2_FRAME_PTR(f) ((volatile uint8_t *)(V2_FRAME_PHYS_BASE + (unsigned long)(f) * PAGE_SIZE))
#endif

/* One page the loader has allocated, kept so a failed load can undo it. */
typedef struct
{
    unsigned long vpn;
    unsigned long slot;
    unsigned long frame;
} v2_elf_page_t;

#endif /* ELF_FRAME_H */
