/*
 * uart_irq.h - IRQ handling, stats snapshot and micro-reboot.
 *
 * Verbatim split from uart.c; included only by uart.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * FIFOs and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_UART_IRQ_H
#define DRIVERS_UART_IRQ_H

void uart_driver_handle_irq(void) {
    if (!u_regs) return;
    u_st.irqs++;
#ifdef __riscv
    /* IIR decode: keep draining while the device reports RX data. */
    for (uint32_t k = 0; k < UART_MAX_DRAIN; k++) {
        uint8_t iir = u_rd(UART_IIR);
        if (iir & UART_IIR_NO_INT) break;
        if ((iir & UART_IIR_ID_MASK) == 0x04u) uart_driver_poll();
        else break; /* THRE/modem: nothing queued in this driver */
    }
#else
    uart_driver_poll();
#endif
}

void uart_driver_stats(uart_stats_t *out) {
    if (!out) return;
    *out = u_st;
    out->tx_used = u_tx_used;
    out->rx_used = u_rx_used;
}

bool uart_driver_irq_armed(void) { return u_irq_enabled; }

void uart_driver_reboot(void) {
    /* Micro-reboot: FIFOs cleared, device re-init with same caps. */
    u_irq_enabled = false;
    uart_driver_init(u_caps);
}

#endif /* DRIVERS_UART_IRQ_H */
