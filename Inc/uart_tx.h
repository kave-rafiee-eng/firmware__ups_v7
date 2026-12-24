#ifndef UART_TX_H
#define UART_TX_H

#include <stdint.h>
#include <stddef.h>

/* USART1 TX-only, 115200 8N1 on PB6. */
void uart_init(void);

/* Non-blocking: copies into a ring buffer (drops if full). */
void uart_write(const char *s);
void uart_write_n(const char *s, uint32_t n);
void uart_write_u32(uint32_t v);
/* Queue CR+LF. */
void uart_write_crlf(void);

/* 200 ms (or TELEMETRY_PERIOD_MS) status line. */
void uart_telemetry_tick_1ms(void);

/* Called from USART1 when the transmit register is empty. */
void uart_on_txe_isr(void);

#endif
