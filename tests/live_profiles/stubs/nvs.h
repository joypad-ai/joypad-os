// Host stand-in for the ESP-IDF NVS calls flash_esp32.c makes: always empty.
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef int esp_err_t;
typedef int nvs_handle_t;
#define ESP_OK 0
#define NVS_READWRITE 1
static inline int nvs_open(const char* n, int m, nvs_handle_t* h) { (void)n; (void)m; *h = 1; return 0; }
static inline int nvs_set_blob(nvs_handle_t h, const char* k, const void* d, size_t n) { (void)h; (void)k; (void)d; (void)n; return 0; }
static inline int nvs_get_blob(nvs_handle_t h, const char* k, void* d, size_t* n) { (void)h; (void)k; (void)d; (void)n; return 1; }
static inline int nvs_commit(nvs_handle_t h) { (void)h; return 0; }
static inline int nvs_erase_all(nvs_handle_t h) { (void)h; return 0; }
static inline const char* esp_err_to_name(int e) { (void)e; return ""; }
