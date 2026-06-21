#pragma once

#include <misc/stdint.h>
#include <sync/spinlock.h>

#define UART_BASE 0x10000000ULL

#define UART_RBR 0
#define UART_THR 0
#define UART_IER 1
#define UART_IIR 2
#define UART_FCR 2
#define UART_LCR 3
#define UART_MCR 4
#define UART_LSR 5

#define UART_IER_ERBI (1 << 0)

#define UART_LSR_DR (1 << 0)
#define UART_LSR_THRE (1 << 5)

#define uart_read_reg(offset) (*(volatile char *)(UART_BASE + (offset)))
#define uart_write_reg(offset, val) (*(volatile char *)(UART_BASE + (offset)) = (val))

#define UART_RBUF_SIZE 256

struct uart_rbuf {
	char buf[UART_RBUF_SIZE];
	u32 head;
	u32 tail;
};

extern struct uart_rbuf uart_rbuf;
extern spinlock_t uart_lock;
extern void *uart_chan;

void uart_init(void);
void uart_putchar(char c);
int uart_getchar(void);
void uart_isr(void);

/* stdout output buffer: collected in ecall context, flushed from timer ISR */
#define UART_OUTBUF_SIZE 4096
void uart_out_putchar(char c);
void uart_out_flush(void);
