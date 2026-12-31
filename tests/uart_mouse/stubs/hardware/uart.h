#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct { volatile uint32_t dr; } uart_hw_t;
typedef struct uart_inst uart_inst_t;
#define uart0 ((uart_inst_t*)1)
#define uart1 ((uart_inst_t*)2)
#define UART_PARITY_NONE 0
unsigned uart_init(uart_inst_t* u, unsigned baud);
void uart_set_format(uart_inst_t* u, unsigned d, unsigned s, int p);
void uart_set_fifo_enabled(uart_inst_t* u, bool e);
void uart_set_irqs_enabled(uart_inst_t* u, bool rx, bool tx);
void uart_write_blocking(uart_inst_t* u, const uint8_t* b, size_t n);
bool uart_is_readable(uart_inst_t* u);
char uart_getc(uart_inst_t* u);
uart_hw_t* uart_get_hw(uart_inst_t* u);
