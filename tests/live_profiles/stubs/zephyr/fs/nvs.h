// Host stand-in for the Zephyr calls flash_nrf.c makes: NVS is always empty.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
struct flash_area { uint32_t fa_off, fa_size; };
struct nvs_fs { const void* flash_device; uint32_t offset, sector_size, sector_count; };
#define FIXED_PARTITION_ID(p) 0
static inline int flash_area_open(int id, const struct flash_area** fa) { static struct flash_area a = {0, 8192}; (void)id; *fa = &a; return 0; }
static inline const void* flash_area_get_device(const struct flash_area* fa) { return fa; }
static inline void flash_area_close(const struct flash_area* fa) { (void)fa; }
static inline int nvs_mount(struct nvs_fs* fs) { (void)fs; return 0; }
static inline int nvs_clear(struct nvs_fs* fs) { (void)fs; return 0; }
static inline ssize_t nvs_read(struct nvs_fs* fs, uint16_t id, void* d, size_t n) { (void)fs; (void)id; (void)d; (void)n; return -2; }
static inline ssize_t nvs_write(struct nvs_fs* fs, uint16_t id, const void* d, size_t n) { (void)fs; (void)id; (void)d; return (ssize_t)n; }
