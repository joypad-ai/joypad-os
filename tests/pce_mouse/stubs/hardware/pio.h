// The PIO: the test supplies the clock edges and collects the output words.
#pragma once
#include "pico/stdlib.h"
typedef int PIO;
typedef struct { int unused; } pio_program_t;
#define pio0 0
static const pio_program_t plex_program, clock_program, select_program;

uint32_t pio_sm_get_blocking(PIO p, uint sm);
void pio_sm_put(PIO p, uint sm, uint32_t word);
static inline bool pio_sm_is_tx_fifo_full(PIO p, uint sm) { (void)p; (void)sm; return false; }
static inline uint pio_sm_get_tx_fifo_level(PIO p, uint sm) { (void)p; (void)sm; return 0; }
static inline bool pio_sm_is_rx_fifo_empty(PIO p, uint sm) { (void)p; (void)sm; return true; }
static inline uint32_t pio_sm_get(PIO p, uint sm) { (void)p; (void)sm; return 0; }
static inline uint pio_add_program(PIO p, const pio_program_t* g) { (void)p; (void)g; return 0; }
static inline int pio_claim_unused_sm(PIO p, bool r) { (void)p; (void)r; return 0; }
#define plex_program_init(...)   ((void)0)
#define clock_program_init(...)  ((void)0)
#define select_program_init(...) ((void)0)
