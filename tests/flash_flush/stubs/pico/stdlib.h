// Host stand-ins for the pico-sdk calls flash.c makes. Flash is a RAM array.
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

extern uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
extern uint64_t fake_time_us;
#define XIP_BASE ((uintptr_t)fake_flash)

typedef uint64_t absolute_time_t;
static inline absolute_time_t get_absolute_time(void) { return fake_time_us; }
static inline int64_t absolute_time_diff_us(absolute_time_t a, absolute_time_t b) { return (int64_t)(b - a); }
static inline void sleep_ms(uint32_t ms) { (void)ms; }
static inline uint32_t save_and_disable_interrupts(void) { return 0; }
static inline void restore_interrupts(uint32_t s) { (void)s; }
static inline void flash_range_erase(uint32_t off, size_t n) { memset(fake_flash + off, 0xFF, n); }
static inline void flash_range_program(uint32_t off, const uint8_t* d, size_t n)
{
    for (size_t i = 0; i < n; i++) fake_flash[off + i] &= d[i];
}
static inline int flash_safe_execute(void (*f)(void*), void* p, uint32_t t) { (void)t; f(p); return PICO_OK; }
