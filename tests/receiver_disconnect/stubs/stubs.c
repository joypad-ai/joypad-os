// Host stubs for what router.c / manager.c / profile.c call outside themselves.
// The settings store is a plain RAM struct: no flash, no debounce.
#include "core/router/router.h"
#include "core/services/storage/flash.h"
#include "core/services/profiles/profile.h"
#include "core/services/profiles/runtime_profile.h"
#include "core/services/players/feedback.h"
#include "core/services/profiles/profile_indicator.h"
#include "platform/platform.h"

uint32_t fake_ms = 1000;
uint32_t platform_time_ms(void) { return fake_ms; }
flash_t g_settings;
flash_t* flash_get_settings(void) { return &g_settings; }
void flash_save(const flash_t* s) { (void)s; }
uint8_t flash_get_active_profile_index(void) { return g_settings.active_profile_index; }
void flash_set_active_profile_index(uint8_t i) { g_settings.active_profile_index = i; }
void flash_set_active_profile_index_deferred(uint8_t i) { g_settings.active_profile_index = i; }
uint8_t flash_get_total_profile_count(void) { return 1 + g_settings.custom_profile_count; }
const custom_profile_t* flash_get_active_custom_profile(void) {
    uint8_t i = g_settings.active_profile_index;
    if (i == 0 || i > g_settings.custom_profile_count) return 0;
    return &g_settings.profiles[i - 1];
}
const runtime_overlay_t* flash_get_overlay(void) { return 0; }
bool flash_load(flash_t* s) { (void)s; return false; }
void flash_set_dpad_mode(uint8_t m) { (void)m; }
void flash_set_shoulder_swap(uint8_t on) { (void)on; }
void feedback_init(void) {}
void feedback_set_led_player(uint8_t i, uint8_t n) { (void)i; (void)n; }
void profile_indicator_init(void) {}
void profile_indicator_task(void) {}
bool leds_is_indicating(void) { return false; }
void leds_indicate_profile(uint8_t n) { (void)n; }
bool profile_indicator_is_active(void) { return false; }
void profile_indicator_trigger(uint8_t n, uint8_t p) { (void)n; (void)p; }
void feedback_set_rumble(uint8_t p, uint8_t l, uint8_t r) { (void)p; (void)l; (void)r; }
uint8_t flash_get_builtin_disabled_mask(void) { return 0; }
void flash_init(void) {}
void flash_save_force(const flash_t* s) { (void)s; }
void platform_reboot(void) {}
void codes_task_for_output(output_target_t t) { (void)t; }
uint32_t custom_profile_apply_buttons(const custom_profile_t* p, uint32_t b) { (void)p; return b; }

// USB host bits router.c asks for when naming a pad.
void* device_interfaces[64];
int hid_get_ctrl_type(uint8_t d, uint8_t i) { (void)d; (void)i; return -1; }
const char* hid_get_product_name(uint8_t d) { (void)d; return "pad"; }
int switch_pro_get_grip_side(uint8_t d, uint8_t i) { (void)d; (void)i; return -1; }
feedback_state_t* feedback_get_state(uint8_t p) { (void)p; return 0; }
uint32_t platform_time_us(void) { return fake_ms * 1000; }
void platform_get_unique_id(uint8_t* b, size_t n) { while (n--) *b++ = 0; }
