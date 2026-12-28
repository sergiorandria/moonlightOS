/*
 * uart_init.h - capability validation, FIFO reset and hardware programming.
 *
 * Verbatim split from uart.c; included only by uart.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * FIFOs and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_UART_INIT_H
#define DRIVERS_UART_INIT_H

bool uart_driver_init(uart_caps_t c) {
    u_regs = NULL;
    u_irq_enabled = false;
    memset(&u_caps, 0, sizeof(u_caps));
    if (c.mmio_len < 8u || c.mmio_base == 0) return false;
#ifdef __CHERI_PURE_CAPABILITY__
    __capability void *cap = (void *)c.mmio_base;
    if (!__builtin_cheri_tag_get(cap)) return false;
    if (__builtin_cheri_length_get(cap) < c.mmio_len) return false;
    u_regs = (__capability volatile uint8_t *)cap;
#else
    /* Hybrid/target range check: UART lives in the MMIO window. */
    if (c.mmio_base < 0x10000000u || c.mmio_base >= 0x20000000u ||
        c.mmio_len > 0x20000000u - c.mmio_base)
        return false;
#if defined(__riscv)
    u_regs = (volatile uint8_t *)c.mmio_base;
#else
    memset(host_uart_regs, 0, sizeof(host_uart_regs));
    host_uart_regs[UART_LSR] = UART_LSR_TX_EMPTY; /* TX always ready on host */
    u_regs = (volatile uint8_t *)host_uart_regs;
#endif
#endif
    u_caps = c;
    memset(u_txfifo, 0, sizeof(u_txfifo));
    memset(u_rxfifo, 0, sizeof(u_rxfifo));
    u_tx_head = u_tx_tail = u_tx_used = 0;
    u_rx_head = u_rx_tail = u_rx_used = 0;
    memset(&u_st, 0, sizeof(u_st));
    u_irq_enabled = false;
#ifdef __riscv
    /* Production init sequence: 8N1, divisor latch (QEMU ignores the baud
     * but real silicon needs it), FIFOs on + cleared, RDA IRQ armed. */
    u_wr(UART_LCR, UART_LCR_DLAB);
    u_wr(0u, 0x01u); /* DLL: 115200 @ 1.8432MHz reference */
    u_wr(1u, 0x00u); /* DLM */
    u_wr(UART_LCR, UART_LCR_8N1);
    u_wr(UART_FCR, (uint8_t)(UART_FCR_ENABLE | UART_FCR_CLEAR_RX | UART_FCR_CLEAR_TX));
    u_wr(UART_IER, UART_IER_RDA);
    u_irq_enabled = true;
#endif
    return true;
}

#endif /* DRIVERS_UART_INIT_H */
