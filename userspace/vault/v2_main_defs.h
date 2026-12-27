/*
 * v2_main_defs.h - protocol ids, wiring constants and RNG bind defines.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the
 * vault single-TU build. Not standalone: relies on headers and
 * helpers included before its include site.
 */
#ifndef V2_MAIN_DEFS_H
#define V2_MAIN_DEFS_H

#define V2_RIGHT_R 0x1UL

#define T_CALL 1
#define T_DELIVER 5
#define T_KEY 8
#define T_KEY_ACK 10

#define R_INVALID (-1L)

/* FDE RPC ids (qrexec namespace; T_KEY/T_KEY_ACK live in the tag space). */
#define VAULT_UNWRAP 7
#define VAULT_REWRAP 8
#define VOL_FORMAT 9

/* keys.sign live-traffic probe (qrexec S2 ASK row, rpc 1): NOT an
 * unwrap — prints the end-to-end marker only. */
#define KEYSSIGN_LIVE 1UL

#define QREXEC_QUBE 2
#define VAULT_QUBE 6
#define CRYPT_QUBE 7

/* Boot wiring (kernel/kboot.c Task 3): vault runs as tid 8, cryptblk as
 * tid 9. Cap ops address tids, so the GRANT names the cryptblk thread. */
#define VAULT_TID 8
#define CRYPT_TID 9

/* Scratch vpn for MAP/WRITE/READ windows (fw/net precedent: ELF image
 * occupies the low vpns only; the image stays < 8 pages by build). */
#define VAULT_SCRATCH_VPN 8

/* Vault cap-table temps: PT_ALLOC returns the first free slot; the R-only
 * copy is minted via a bounded ladder over high slots the ELF image never
 * reaches (image low slots + runtime allocs grow from 0). */
#define VAULT_MINT_LO 24UL
#define VAULT_MINT_HI 32UL

/* Task-4 contract: cryptblk keeps this cap-table slot free so the vault's
 * key-frame GRANT always has an empty dst (grant needs an empty dst). */
#define CRYPT_KEY_SLOT 20L

/* Ack-wait bound (Task 4 ratification): ~2s (DTB timebase, scaled) + an iteration
 * backstop (the time bound fires first while traffic flows). Each loop
 * pass blocks in RECV until some message arrives, then re-checks the
 * deadline: the bound fires on any wakeup after expiry, never while the
 * ack is still plausibly in flight. */
#define VAULT_ACK_TIMEOUT_TICKS (2UL * u_tick_hz_cached())
#define VAULT_ACK_POLL_BOUND 2000000

#endif /* V2_MAIN_DEFS_H */
