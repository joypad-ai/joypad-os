// Host stand-ins for the pico-sdk calls flash.c and amiga_device.c make.
// Flash is a RAM array; GPIO does nothing.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define FLASH_PAGE_SIZE 256u
#define FLASH_SECTOR_SIZE 4096u
#define PICO_FLASH_SIZE_BYTES (64u * 1024u)
#define PICO_OK 0
#define CFG_TUD_ENABLED 0
#define __no_inline_not_in_flash_func(f) f
#define __not_in_flash_func(f) f

typedef unsigned int uint;
extern uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
extern uint64_t fake_time_us;
#define XIP_BASE ((uintptr_t)fake_flash)

typedef uint64_t absolute_time_t;
static inline absolute_time_t get_absolute_time(void) { return fake_time_us; }
static inline uint32_t to_ms_since_boot(absolute_time_t t) { return (uint32_t)(t / 1000); }
static inline int64_t absolute_time_diff_us(absolute_time_t a, absolute_time_t b) { return (int64_t)(b - a); }
static inline void sleep_ms(uint32_t ms) { (void)ms; }
static inline void busy_wait_us(uint32_t us) { (void)us; }
static inline void tight_loop_contents(void) {}
static inline uint32_t save_and_disable_interrupts(void) { return 0; }
static inline void restore_interrupts(uint32_t s) { (void)s; }
static inline void flash_range_erase(uint32_t off, size_t n) { memset(fake_flash + off, 0xFF, n); }
static inline void flash_range_program(uint32_t off, const uint8_t* d, size_t n)
{
    for (size_t i = 0; i < n; i++) fake_flash[off + i] &= d[i];
}
static inline int flash_safe_execute(void (*f)(void*), void* p, uint32_t t) { (void)t; f(p); return PICO_OK; }

#define GPIO_IN 0
#define GPIO_OUT 1
#define GPIO_IRQ_EDGE_FALL 4u
#define GPIO_IRQ_EDGE_RISE 8u
typedef void (*gpio_irq_callback_t)(uint, uint32_t);
static inline void gpio_init(uint p) { (void)p; }
static inline void gpio_put(uint p, bool v) { (void)p; (void)v; }
static inline void gpio_set_dir(uint p, bool o) { (void)p; (void)o; }
static inline void gpio_pull_up(uint p) { (void)p; }
static inline void gpio_set_irq_enabled(uint p, uint32_t e, bool on) { (void)p; (void)e; (void)on; }
static inline void gpio_set_irq_enabled_with_callback(uint p, uint32_t e, bool on, gpio_irq_callback_t cb)
{ (void)p; (void)e; (void)on; (void)cb; }

// BOOTSEL reads as "not pressed".
#define IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB 12
#define IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS 0x3000u
static struct { struct { uint32_t ctrl; } io[6]; } ioqspi_fake;
static struct { uint32_t gpio_hi_in; } sio_fake = {0xFFFFFFFFu};
#define ioqspi_hw (&ioqspi_fake)
#define sio_hw (&sio_fake)
static inline void hw_write_masked(uint32_t* r, uint32_t v, uint32_t m) { *r = (*r & ~m) | (v & m); }
