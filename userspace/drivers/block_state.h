/*
 * block_state.h - driver state and host-sim virtual device state.
 *
 * Verbatim split from block.c; included only by block.c as the driver
 * translation unit. Not standalone: shares device state, ring tables
 * and helpers defined in earlier unity headers.
 */
#ifndef BLOCK_STATE_H
#define BLOCK_STATE_H

typedef struct
{
    uintptr_t paddr;  /* DMA buffer (pool-relative paddr) */
    size_t len;       /* bytes, multiple of 512 */
    uint32_t sector;  /* first LBA */
    uint8_t is_write; /* 0 = read (device writes), 1 = write (device reads) */
    uint8_t in_use;   /* owned by device */
    uint8_t done;     /* device completed, awaiting drain */
    uint8_t status;   /* 0 = ok, nonzero = device error */
} blk_req_t;

typedef struct
{
    uint64_t reads;
    uint64_t writes;
    uint64_t read_bytes;
    uint64_t write_bytes;
    uint64_t errors;
    uint64_t irqs;
    uint16_t pending;
} blk_stats_t;

static blk_caps_t caps;
static volatile uint32_t *blk_regs;
#if !defined(__riscv)
/* Host-sim virtual device: the driver's own MMIO window (identity regs at
 * proper virtio-mmio offsets) plus a real split-virtqueue model (avail ring
 * fed by enqueue, used ring fed by block_device_emulate, drained by the IRQ
 * path). Same triple/owner discipline as the __riscv target so host tests
 * exercise the real completion path instead of poking shadow state. */
static uint32_t host_blk_regs[256] __attribute__((aligned(4096)));
#define BLK_HOST_TRIPLES BLK_QSIZE /* one triple per shadow slot */
static struct vring_desc h_desc[BLK_HOST_TRIPLES * 3u];
static struct vring_avail_q h_avail;
static volatile struct vring_used_q h_used;
static uint16_t h_seen; /* driver drain cursor into h_used */
static uint8_t h_free[BLK_QSIZE];
static uint16_t h_free_n;
static int h_owner[BLK_QSIZE]; /* triple -> shadow slot, -1 = free */
static uint8_t h_hdr[BLK_QSIZE][16];
static uint8_t h_status[BLK_QSIZE];

static void block_host_reset(void)
{
    memset(host_blk_regs, 0, sizeof(host_blk_regs));
    /* Bound-device identity: virtio-mmio magic, modern version, blk ID. */
    host_blk_regs[VMM_MAGIC / 4u] = VIRTIO_MAGIC_VAL;
    host_blk_regs[VMM_VERSION / 4u] = 2u;
    host_blk_regs[VMM_DEVICE_ID / 4u] = VIRTIO_DEV_BLK;
    memset(h_desc, 0, sizeof(h_desc));
    memset(&h_avail, 0, sizeof(h_avail));
    memset((void *)&h_used, 0, sizeof(h_used));
    h_seen = 0;
    h_free_n = 0;
    for (uint16_t i = 0; i < BLK_QSIZE; i++)
    {
        h_free[h_free_n++] = (uint8_t)i;
        h_owner[i] = -1;
    }
    memset(h_hdr, 0, sizeof(h_hdr));
    memset(h_status, 0, sizeof(h_status));
}
#endif
static uint8_t *dma_pool;
static size_t dma_pool_size;

/* DMA pool window: the only region this driver may name to the device. */
static uintptr_t g_dma_base = 0;
static size_t g_dma_len = 0;

static blk_req_t blk_q[BLK_QSIZE];
static uint16_t blk_head;
static uint16_t blk_pending;
static blk_stats_t blk_st;
static uint32_t g_nsectors = BLK_DEFAULT_SECTORS;


#endif /* BLOCK_STATE_H */
