/*
 * uart_rx.h - non-blocking receive, simulated RX and bounded RX drain.
 *
 * Verbatim split from uart.c; included only by uart.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * FIFOs and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_UART_RX_H
#define DRIVERS_UART_RX_H

/* Non-blocking receive: byte 0-255, or -1 when empty. */
int uart_driver_getc(void) {
    if (!u_regs) return -1;
    uart_driver_poll();
    if (u_rx_used == 0) return -1;
    int c = u_rxfifo[u_rx_tail];
    u_rx_tail = (uint16_t)((u_rx_tail + 1u) & (UART_FIFO_SIZE - 1u));
    u_rx_used--;
    u_st.rx_used = u_rx_used;
    return c;
}

/* Test hook: inject one serial byte as if the device raised RDA. */
void uart_driver_sim_rx(uint8_t b) {
    if (u_rx_used >= UART_FIFO_SIZE) { u_st.rx_drops++; return; }
    u_rxfifo[u_rx_head] = b;
    u_rx_head = (uint16_t)((u_rx_head + 1u) & (UART_FIFO_SIZE - 1u));
    u_rx_used++;
    u_st.rx_bytes++;
    u_st.rx_used = u_rx_used;
}

/* Drain device RX + report IRQ (bounded: 32 bytes per call). */
void uart_driver_poll(void) {
    uint32_t n = 0;
    if (!u_regs) return;
    while (n < UART_MAX_DRAIN) {
        if (!(u_rd(UART_LSR) & UART_LSR_RX_READY)) break;
        uint8_t b = u_rd(UART_RBR);
        if (u_rx_used >= UART_FIFO_SIZE) {
            u_st.rx_drops++;
            u_st.overruns++;
        } else {
            u_rxfifo[u_rx_head] = b;
            u_rx_head = (uint16_t)((u_rx_head + 1u) & (UART_FIFO_SIZE - 1u));
            u_rx_used++;
            u_st.rx_bytes++;
        }
        n++;
    }
    u_st.rx_used = u_rx_used;
}

#endif /* DRIVERS_UART_RX_H */
