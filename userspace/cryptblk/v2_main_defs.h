/*
 * v2_main_defs.h - protocol ids, layout constants, transport/geometry defines and state types.
 *
 * Verbatim split from v2_main.c; included only by v2_main.c in the
 * cryptblk single-TU build. Not standalone: relies on headers and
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

/* RPC / op ids (T_CALL op namespace for the direct FS path; T_DELIVER
 * rpc namespace shared with qrexec: VOL_FORMAT 9. Task 5 models these). */
#define VOL_FORMAT 9
#define CR_FS_OPEN 1
#define CR_FS_READ 2
#define CR_FS_WRITE 3
#define CR_FS_CLOSE 4
#define CR_FS_STAT 5
#define CR_FS_BLK0 6
#define CR_FS_DGET 7  /* a = 8-byte word offset in the persistent disk */
#define CR_FS_DPUT 8  /* a = word offset, b = data word (buffered) */
#define CR_FS_DSYNC 9 /* flush the buffered disk sector to the volume */

/* Fixed files (superblock entries). */
#define CR_FILE_PROBE 1UL
#define CR_FILE_BLK0 2UL
#define CR_FILE_DISK 3UL

#define QREXEC_QUBE 2
#define VAULT_QUBE 6
#define CRYPT_QUBE 7
#define CR_OWNER_ANY 0xFFFFFFFFUL

#define VAULT_TID 8
#define CRYPT_TID 9

/* Task-4 contract (mirrors vault): the vault's key-frame GRANT lands in
 * this cap-table slot; the ELF never PT_ALLOCs into it (concurrent live
 * allocs stay <= 2: the two DMA frames). */
#define CRYPT_KEY_SLOT 20L

/* Scratch vpn for the key-consume MAP window (image occupies the low vpns
 * only; the image stays < 8 pages by build). */
#define CRYPT_SCRATCH_VPN 8

/* DMA windows (the ABI's frame-window base + vpn*4096; high vpns like net
 * 16/17). ML_U_FRAME_VA is services/v2_uabi.h's one formula. */
#define CRYPT_DMA_Q_VPN 16
#define CRYPT_DMA_D_VPN 17
#define CRYPT_DMA_Q_VA ML_U_FRAME_VA(CRYPT_DMA_Q_VPN)
#define CRYPT_DMA_D_VA ML_U_FRAME_VA(CRYPT_DMA_D_VPN)
#define CRYPT_SCRATCH_VA ML_U_FRAME_VA(CRYPT_SCRATCH_VPN)

/* Transport: virtio-blk on an MMIO transport. The kernel maps EXACTLY the
 * virtio-blk transport page it discovered at boot at BLK_UVA (R1.2; the
 * tid-9 U-leaf at VPN[1]=6, RW never X), so the driver confirms that one
 * page with an identity read instead of scanning. If no blk transport was
 * discovered the kernel maps a read-only zero page here, so the probe reads
 * zeros and the driver parks without faulting. */
#define BLK_IRQ_BIT 0x2L
#define BLK_UVA 0x80C00000UL

/* virtio-mmio register offsets the driver still READS. R1.4: the kernel owns
 * the device and is the only writer of the status/feature/queue registers, so
 * the driver keeps only the identity, interrupt and config offsets; the one
 * store it issues (IACK) is served from the kernel's fault path. */
#define BLK_R_MAGIC 0x000u
#define BLK_R_VERSION 0x004u
#define BLK_R_DEVICE_ID 0x008u
#define BLK_R_ISTATUS 0x060u
#define BLK_R_IACK 0x064u
#define BLK_R_CONFIG 0x100u

#define BLK_MAGIC_VAL 0x74726976u
#define BLK_DEV_BLK 2u

#define BLK_T_IN 0u
#define BLK_T_OUT 1u

/* ~2s deadline scaled from the DTB timebase (cached) + iteration backstop. */
#define BLK_IRQ_TIMEOUT_TICKS (2UL * u_tick_hz_cached())
#define BLK_POLL_BOUND 2000000

/* Demo geometry (documented above). */
#define CR_HDR_SECTORS 2UL
#define CR_CANARY_SEC 2UL
#define CR_SUPER_SEC 3UL
#define CR_SCRATCH_SEC 5UL
#define CR_ARENA_BASE 8UL
#define CR_ARENA_LEN 56UL
#define CR_TAG_BASE 32768UL
#define CR_SUPER_MAGIC 0x3142535450595243UL /* "CRYPTSB1" LE */
#define CR_SUPER_NFILES 3UL

/* Persistent data region: the shell owns it (owner ANY) and stores its
 * filesystem image here. 12 sectors = 48 KiB, encrypted like any other
 * sector (AEAD under the VMK), so the on-disk bytes carry no plaintext. */
#define CR_DISK_LEN 12UL

/* Production: KEK derives from the vault's fresh four-word RANDOM seed +
 * per-volume salt via pbkdf2_hmac_sha256 (no compiled-in vectors, no fixed
 * format seed). The seed arrives through crypt_get_seed below (RANDOM_REQ
 * on EP8; four words from vault qube6 on EP9, R3.1); the format salt/VMK
 * come from fresh drbg_generate_production bytes (no fixed DRBG seed). */
/* Production KDF work factor (OWASP 2023): format stamps new slots at
 * KDF_ITERS_DEFAULT. Unlock honors the per-slot stored iters, so
 * pre-migration volumes (8192-iter demo factor) keep unlocking. */
#define CRYPT_KDF_SMOKE_ITERS KDF_ITERS_DEFAULT

struct blk_used_elem {
    uint32_t id;
    uint32_t len;
};

struct blk_used {
    uint16_t flags;
    uint16_t idx;
    struct blk_used_elem ring[16];
};

/* One superblock file entry (owner + extent ride beside the dirent). */
typedef struct {
    layout_dirent_t dent;
    uint32_t owner;
    uint64_t start;
    uint64_t len;
} crypt_fent_t;

/* FD table entry (v1-VFS discipline: bound to the creating sender). */
typedef struct {
    int valid;
    unsigned long ino;
    unsigned long owner_tid;
    unsigned long owner_qube;
    unsigned long off;
} crypt_fd_t;

#define CR_FDS_MAX 8

/* Whole ELF state: single stack-local struct in cryptblk_main (no
 * globals cross qubes). io[] is the ONE 4K staging buffer: crypto is
 * in-place and tag RMW reuses it sequentially, so peak stack stays
 * ~8K under the 8KB U-stack. */
typedef struct {
    volatile uint32_t *regs;
    long slot_q;
    long slot_d;
    uint64_t capacity; /* device 512B sectors (config) */
    uint16_t expect_used;
    unsigned long disk_io; /* 512B requests issued (leak leg: no I/O pin) */
    uint8_t vmk[32];
    int vmk_valid;
    vol_header_t hdr;
    int hdr_valid;
    layout_alloc_t arena;
    crypt_fent_t files[3];
    unsigned long nfiles;
    crypt_fd_t fds[CR_FDS_MAX];
    /* One-sector write-back cache for the persistent region: word-granular
     * DPUT would otherwise re-read and re-seal a whole 4 KiB sector per
     * 8-byte word. Flushed on sector change, on any non-D* op, and on
     * CR_FS_DSYNC. cache_sec 0 with cache_valid 0 means empty. */
    unsigned long cache_sec;
    int cache_valid;
    int cache_dirty;
    /* The 4 KiB AEAD staging buffer is file-scope (cr_io), not a member:
     * the struct plus a sector-sized member does not fit the 8 KiB user
     * stack next to the format/unlock frames. The service is single
     * threaded, so this buffer has exactly one user at a time. */
    uint8_t *io;
} crypt_state_t;

#define CR_IO_SZ 4096UL
static uint8_t cr_io[CR_IO_SZ];

#endif /* V2_MAIN_DEFS_H */
