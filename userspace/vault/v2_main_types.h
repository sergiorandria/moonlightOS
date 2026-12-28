/*
 * v2_main_types.h - KEK table record type.
 *
 * Verbatim split from vault v2_main.c; included only by v2_main.c
 * in the vault single-TU build. Not standalone: shares KEK table,
 * VMK state and RNG hooks defined in this TU.
 */
#ifndef V2_MAIN_TYPES_H
#define V2_MAIN_TYPES_H

typedef struct
{
    uint32_t label;
    int valid;
    uint8_t key[32];
} vault_kek_t;

#endif /* V2_MAIN_TYPES_H */
