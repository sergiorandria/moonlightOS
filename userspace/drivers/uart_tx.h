/*
 * uart_tx.h - non-blocking transmit and bounded TX pump.
 *
 * Verbatim split from uart.c; included only by uart.c in the driver
 * single-TU build. Not standalone: shares caps, register accessors,
 * FIFOs and stats defined in earlier unity headers.
 */
#ifndef DRIVERS_UART_TX_H
#define DRIVERS_UART_TX_H

/* Non-blocking transmit: 0 on success, -1 when the TX FIFO is full. */
int uart_driver_putc(char c) {
    if (!u_regs) return -1;
    if (u_tx_used >= UART_FIFO_SIZE) { u_st.tx_drops++; return -1; }
    u_txfifo[u_tx_head] = (uint8_t)c;
    u_tx_head = (uint16_t)((u_tx_head + 1u) & (UART_FIFO_SIZE - 1u));
    u_tx_used++;
    u_st.tx_used = u_tx_used;
    /* Push down to the THR while the holding register is empty (bounded:
     * at most one byte per call keeps putc O(1) and WCET-flat). */
    if ((u_rd(UART_LSR) & UART_LSR_TX_EMPTY) && u_tx_used > 0) {
        u_wr(UART_THR, u_txfifo[u_tx_tail]);
        u_tx_tail = (uint16_t)((u_tx_tail + 1u) & (UART_FIFO_SIZE - 1u));
        u_tx_used--;
        u_st.tx_bytes++;
        u_st.tx_used = u_tx_used;
    }
    return 0;
}

/* Pump the TX FIFO to the device (bounded: 32 bytes per call). */
uint16_t uart_driver_tx_pump(void) {
    uint16_t n = 0;
    if (!u_regs) return 0;
    while (u_tx_used > 0 && n < UART_MAX_DRAIN) {
        if (!(u_rd(UART_LSR) & UART_LSR_TX_EMPTY)) break;
        u_wr(UART_THR, u_txfifo[u_tx_tail]);
        u_tx_tail = (uint16_t)((u_tx_tail + 1u) & (UART_FIFO_SIZE - 1u));
        u_tx_used--;
        u_st.tx_bytes++;
        n++;
    }
    u_st.tx_used = u_tx_used;
    return n;
}

#endif /* DRIVERS_UART_TX_H */
