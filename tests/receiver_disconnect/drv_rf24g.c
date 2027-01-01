// The real 2.4 GHz receiver driver with its radio left out.
#include "native/host/rf24g/rf24g_host.c"
void rf_button_b(void) { s_initialized = true; s_slot.linked = true; ring_push(SF30_B, 0); rf24g_host_task(); }
void rf_link_lost(void) { drop_slot_link(); rf24g_host_task(); }
void rf24g_hal_init(uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint8_t e, uint8_t f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; }
void rf24g_hal_ce(bool on) { (void)on; }
void rf24g_hal_spi_xfer(const uint8_t* tx, uint8_t* rx, size_t n) { (void)tx; if (rx) memset(rx, 0, n); }
void rf24g_hal_irq_attach(rf24g_hal_irq_cb_t cb) { (void)cb; }
uint32_t rf24g_hal_time_us(void) { return 0; }
void rf24g_hal_alarm_schedule(uint32_t at, rf24g_hal_alarm_cb_t cb) { (void)at; (void)cb; }
