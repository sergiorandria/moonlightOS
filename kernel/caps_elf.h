/*
 * caps_elf.h - ELF validation and mapping helpers.
 *
 * Verbatim split from caps.h; included only by caps.h and compiled
 * in the same TU. Not standalone: depends on types and macros from
 * caps.h and earlier capability unity headers.
 */
#ifndef V2_CAPS_ELF_H
#define V2_CAPS_ELF_H

/* ELF validation (mirrors elf_ok): magic, 1..4 segments, each 1..512
 * pages, never W+X. */
static inline int v2_elf_ok(int magic_ok, const v2_phdr_t *ph, unsigned long n)
{
    unsigned long i;
    if (!magic_ok)
        return 0;
    if (n < 1 || n > (unsigned long)V2_PHDRS_MAX)
        return 0;
    if (!ph)
        return 0;
    for (i = 0; i < n; i++)
    {
        if (ph[i].len < 1 || ph[i].len > (unsigned long)V2_SEG_LEN_MAX)
            return 0;
        if (ph[i].write && ph[i].exec)
            return 0;
    }
    return 1;
}

/* Pages the loader maps (mirrors elf_map): (vpn, writable) per page. */
static inline unsigned long v2_elf_map_count(const v2_phdr_t *ph, unsigned long n)
{
    unsigned long i, total = 0;
    if (!ph)
        return 0;
    for (i = 0; i < n; i++)
        total += ph[i].len;
    return total;
}

static inline int v2_elf_map(const v2_phdr_t *ph, unsigned long n, unsigned long *out_vpn, int *out_w,
                             unsigned long cap, unsigned long *out_n)
{
    unsigned long i, k, at = 0;
    if (!ph || !out_vpn || !out_w || !out_n)
        return V2_ERR_INVALID;
    *out_n = 0;
    if (v2_elf_map_count(ph, n) > cap)
        return V2_ERR_OVERFLOW;
    for (i = 0; i < n; i++)
    {
        for (k = 0; k < ph[i].len; k++)
        { /* bound: V2_SEG_LEN_MAX */
            out_vpn[at] = ph[i].vpn + k;
            out_w[at] = ph[i].write ? 1 : 0;
            at++;
        }
    }
    *out_n = at;
    return V2_OK;
}

#endif /* V2_CAPS_ELF_H */
