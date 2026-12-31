// Host stand-ins for the pico-sdk calls pcengine_device.c makes.
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

#define __not_in_flash_func(f) f
typedef unsigned int uint;

extern uint64_t fake_time_us;
typedef uint64_t absolute_time_t;
static inline absolute_time_t get_absolute_time(void) { return fake_time_us; }
static inline int64_t absolute_time_diff_us(absolute_time_t a, absolute_time_t b) { return (int64_t)(b - a); }

#define GPIO_OUT 1
static inline void gpio_init(uint p) { (void)p; }
static inline void gpio_put(uint p, bool v) { (void)p; (void)v; }
static inline void gpio_set_dir(uint p, bool o) { (void)p; (void)o; }

static struct { uint32_t gpio_oe_set, gpio_set; } sio_fake;
#define sio_hw (&sio_fake)
