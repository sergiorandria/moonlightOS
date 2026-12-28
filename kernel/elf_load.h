/*
 * elf_load.h - in-place native load wrapper.
 *
 * Verbatim split from elf.c; included only by elf.c in each
 * including single-TU build. Not standalone: shares frame view,
 * page records and loader helpers defined in earlier unity headers.
 */
#ifndef ELF_LOAD_H
#define ELF_LOAD_H

/* In-place load: the native path, unchanged. */
int v2_elf_load(const uint8_t *elf_data, size_t elf_size, v2_caps_t *caps, unsigned long cur_tid,
                uint64_t *out_entry, uint64_t *out_brk)
{
    return v2_elf_load_at(elf_data, elf_size, caps, cur_tid, 0, out_entry, out_brk);
}

#endif /* ELF_LOAD_H */
