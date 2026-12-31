#pragma once
#include <stdbool.h>
#define UART0_IRQ 20
#define UART1_IRQ 21
void irq_set_exclusive_handler(int irq, void (*h)(void));
void irq_set_enabled(int irq, bool e);
