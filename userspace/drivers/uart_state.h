/*
 * uart_state.h - 16550A registers, capability and stats types, FIFOs and accessors.
 *
 * Verbatim split from uart.c; included only by uart.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * FIFOs and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_UART_STATE_H
#define DRIVERS_UART_STATE_H

/* 16550A register offsets (DLAB=0) */
#define UART_RBR 0u /* RX (read) */
#define UART_THR 0u /* TX (write) */
#define UART_IER 1u
#define UART_IIR 2u
#define UART_FCR 2u /* (write) */
#define UART_LCR 3u
#define UART_LSR 5u

#define UART_LSR_RX_READY 0x01u
#define UART_LSR_TX_EMPTY 0x20u
#define UART_IER_RDA      0x01u
#define UART_IIR_NO_INT   0x01u
#define UART_IIR_ID_MASK  0x0eu
#define UART_FCR_ENABLE   0x01u
#define UART_FCR_CLEAR_RX 0x02u
#define UART_FCR_CLEAR_TX 0x04u
#define UART_LCR_DLAB     0x80u
#define UART_LCR_8N1      0x03u

#define UART_FIFO_BITS 8
#define UART_FIFO_SIZE (1u << UART_FIFO_BITS)
#define UART_MAX_DRAIN 32u
#define UART_VIRT_IRQ 10u

typedef struct {
    uintptr_t mmio_base;
    size_t mmio_len;
    uint32_t irq; /* expect UART_VIRT_IRQ on riscv-virt */
} uart_caps_t;

typedef struct {
    uint64_t tx_bytes;
    uint64_t rx_bytes;
    uint64_t tx_drops;
    uint64_t rx_drops;
    uint64_t irqs;
    uint64_t overruns;
    uint16_t tx_used;
    uint16_t rx_used;
} uart_stats_t;

static uart_caps_t u_caps;
static volatile uint8_t *u_regs;
#if !defined(__riscv)
static uint8_t host_uart_regs[8] __attribute__((aligned(4096)));
#endif
static uint8_t u_txfifo[UART_FIFO_SIZE];
static uint8_t u_rxfifo[UART_FIFO_SIZE];
static uint16_t u_tx_head, u_tx_tail, u_tx_used;
static uint16_t u_rx_head, u_rx_tail, u_rx_used;
static uart_stats_t u_st;
static bool u_irq_enabled;

void uart_driver_poll(void); /* forward: getc polls before poll is defined */

static inline uint8_t u_rd(uint32_t off) {
    return *(volatile uint8_t *)(u_regs + off);
}

static inline void u_wr(uint32_t off, uint8_t v) {
    *(volatile uint8_t *)(u_regs + off) = v;
}

#endif /* DRIVERS_UART_STATE_H */
