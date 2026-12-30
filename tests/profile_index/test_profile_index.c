// Host test for #217: the built-in and the custom profile selection must not
// overwrite each other. Runs the real profile.c and flash.c on a RAM "flash".
//
// Build and run from this directory:
//   cc -std=gnu11 -Istubs -I../../src test_profile_index.c -o test_profile_index && ./test_profile_index
// Prints "ALL PASS" and exits 0 when every check holds.

#include <stdio.h>
static int quiet(const char* f, ...) { (void)f; return 0; }
#define printf quiet
#include "core/services/storage/flash.c"
#include "core/services/profiles/profile.c"
#undef printf

uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
uint64_t fake_time_us;

// --- collaborators profile.c calls but this test does not care about --------
uint32_t platform_time_ms(void) { return (uint32_t)(fake_time_us / 1000); }
void leds_indicate_profile(uint8_t i) { (void)i; }
void profile_indicator_trigger(uint8_t i, uint8_t n) { (void)i; (void)n; }
void feedback_set_rumble(uint8_t p, uint8_t l, uint8_t r) { (void)p; (void)l; (void)r; }
void feedback_set_led_player(uint8_t p, uint8_t n) { (void)p; (void)n; }
const profile_t* runtime_profile_get_active(output_target_t o) { (void)o; return NULL; }
output_target_t router_get_primary_output(void) { return OUTPUT_TARGET_GAMECUBE; }

#define OUT OUTPUT_TARGET_GAMECUBE
static const profile_t builtins[5] = {
    {.name = "b0"}, {.name = "b1"}, {.name = "b2"}, {.name = "b3"}, {.name = "b4"},
};
static profile_set_t set = {.profiles = builtins, .profile_count = 5, .default_index = 0};
static profile_config_t cfg = {.output_profiles = {[OUT] = &set}};

static int failures;
#define CHECK(what, got, want) do { int g_ = (got), w_ = (want); \
    fprintf(stdout, "%s %-62s got %d want %d\n", g_ == w_ ? "ok  " : "FAIL", what, g_, w_); \
    failures += g_ != w_; } while (0)

static void boot(void)
{
    runtime_settings_loaded = false;
    ephemeral_active = false;
    ephemeral_active_idx = -1;
    memset(active_index, 0, sizeof(active_index));
    flash_init();
    profile_init(&cfg);
}

static void settle_and_reboot(void)
{
    fake_time_us += 6000000;  // past the save debounce
    flash_task();
    boot();
}

// Erase, then store a record holding `customs` custom profiles whose first
// settings byte is `byte0`, i.e. what older firmware left behind.
static void start_from(uint8_t byte0, uint8_t customs)
{
    static flash_t rec;
    memset(fake_flash, 0xFF, sizeof(fake_flash));
    memset(&rec, 0, sizeof(rec));
    for (int i = 0; i < customs; i++) custom_profile_init(&rec.profiles[i], "c");
    rec.custom_profile_count = customs;
    ((uint8_t*)&rec)[8] = byte0;
    save_pending = false;
    current_sequence = 0;
    flash_save_now(&rec);
    boot();
}

static int custom(void)  // active custom profile, 1-based; 0 = none
{
    const custom_profile_t* c = flash_get_active_custom_profile();
    return c ? (int)(c - flash_get_settings()->profiles) + 1 : 0;
}
static int builtin(void) { return profile_get_active_index(OUT); }

// What PROFILE.SET does for a built-in profile.
static void web_select_builtin(uint8_t i)
{
    flash_set_active_profile_index(0);
    profile_set_active(OUT, i);
}

int main(void)
{
    start_from(0, 4);
    web_select_builtin(2);
    CHECK("built-in 2 picked, 4 customs stored: custom applied now", custom(), 0);
    CHECK("  built-in now", builtin(), 2);
    settle_and_reboot();
    CHECK("  custom applied after reboot", custom(), 0);
    CHECK("  built-in after reboot", builtin(), 2);

    start_from(0, 4);
    flash_set_active_profile_index(3);
    settle_and_reboot();
    CHECK("custom 3 picked: custom after reboot", custom(), 3);
    CHECK("  built-in after reboot is the default", builtin(), 0);

    start_from(0, 4);
    web_select_builtin(4);
    flash_set_active_profile_index(1);
    settle_and_reboot();
    CHECK("built-in 4, then custom 1: custom after reboot", custom(), 1);
    CHECK("  built-in 4 is remembered underneath", builtin(), 4);

    start_from(0, 1);
    web_select_builtin(0);
    settle_and_reboot();
    CHECK("built-in 0 picked: custom after reboot", custom(), 0);
    CHECK("  built-in after reboot", builtin(), 0);

    // An app with a non-zero default keeps it when only something else is saved.
    set.default_index = 1;
    start_from(0, 0);
    CHECK("default_index 1, nothing picked: built-in", builtin(), 1);
    web_select_builtin(0);
    settle_and_reboot();
    CHECK("  built-in 0 picked over default 1", builtin(), 0);
    set.default_index = 0;

    // Records written by older firmware.
    start_from(3, 0);
    CHECK("old record 3, no customs: built-in", builtin(), 3);
    CHECK("  custom", custom(), 0);
    custom_profile_init(&flash_get_settings()->profiles[0], "new");
    flash_get_settings()->custom_profile_count = 1;
    flash_save(flash_get_settings());
    settle_and_reboot();
    CHECK("  then a custom is created: custom not applied", custom(), 0);
    CHECK("  built-in kept", builtin(), 3);

    start_from(4, 2);
    CHECK("old record 4, 2 customs: built-in", builtin(), 4);
    CHECK("  custom", custom(), 0);

    start_from(2, 4);
    CHECK("old record 2, 4 customs (ambiguous): custom kept", custom(), 2);

    fprintf(stdout, failures ? "%d FAILED\n" : "ALL PASS\n", failures);
    return failures != 0;
}
