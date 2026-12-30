// Host test for #217: usb2ami's saved settings must stay clear of the other
// fields in flash_t. Runs the real amiga_device.c and flash.c on a RAM "flash".
//
// Build and run from this directory:
//   cc -std=gnu11 -Istubs -I../../src -I../../src/native/device/amiga \
//      test_amiga_settings.c -o test_amiga_settings && ./test_amiga_settings
// Prints "ALL PASS" and exits 0 when every check holds.

#include <stdio.h>
static int quiet(const char* f, ...) { (void)f; return 0; }
#define printf quiet
#include "core/services/storage/flash.c"
#include "native/device/amiga/amiga_device.c"
#undef printf

uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
uint64_t fake_time_us;

void leds_set_color(uint8_t r, uint8_t g, uint8_t b) { (void)r; (void)g; (void)b; }
void router_set_tap(output_target_t o, router_tap_callback_t cb) { (void)o; (void)cb; }

static int failures, checks;
static void check(const char* what, int got, int want)
{
    checks++;
    if (got == want) return;
    failures++;
    fprintf(stdout, "FAIL %s: got %d want %d\n", what, got, want);
}

static void boot(void)
{
    runtime_settings_loaded = false;
    current_platform = AMIGA_PLATFORM_AMIGA;
    for (int i = 0; i < AMIGA_PLATFORM_COUNT; i++) dpi[i] = DPI_DEFAULT;
    flash_init();
    load_settings();
}

static void settle_and_reboot(void)
{
    fake_time_us += 6000000;  // past the save debounce
    flash_task();
    boot();
}

static void check_settings(const char* what, int p, int a, int c, int s)
{
    check(what, current_platform, p);
    check(what, dpi[AMIGA_PLATFORM_AMIGA], a);
    check(what, dpi[AMIGA_PLATFORM_C64], c);
    check(what, dpi[AMIGA_PLATFORM_ATARI_ST], s);
}

int main(void)
{
    memset(fake_flash, 0xFF, sizeof(fake_flash));
    boot();
    check_settings("blank flash gives the defaults", 0, 2, 2, 2);

    // Every combination survives the packing.
    for (int p = 0; p < AMIGA_PLATFORM_COUNT; p++)
        for (int a = DPI_MIN; a <= DPI_MAX; a++)
            for (int c = DPI_MIN; c <= DPI_MAX; c++)
                for (int s = DPI_MIN; s <= DPI_MAX; s++) {
                    current_platform = (amiga_platform_t)p;
                    dpi[0] = a; dpi[1] = c; dpi[2] = s;
                    save_settings();
                    current_platform = AMIGA_PLATFORM_AMIGA;
                    dpi[0] = dpi[1] = dpi[2] = DPI_DEFAULT;
                    load_settings();
                    check_settings("round trip", p, a, c, s);
                }

    // A save must leave every byte outside the two owned ones alone, including
    // the bytes the next global setting will be carved from.
    flash_t* rec = flash_get_settings();
    uint8_t before[sizeof(flash_t)];
    memcpy(before, rec, sizeof(before));
    current_platform = AMIGA_PLATFORM_ATARI_ST;
    dpi[0] = 1; dpi[1] = 8; dpi[2] = 5;
    save_settings();
    for (size_t i = 0; i < sizeof(before); i++)
        if (i < 30 || i > 31) check("byte outside amiga_settings", ((uint8_t*)rec)[i], before[i]);

    settle_and_reboot();
    check_settings("settings survive a reboot", 2, 1, 8, 5);

    // Unpacked bytes from an older self-built usb2ami read as never saved.
    static const uint8_t old[4] = {1, 3, 4, 5};
    memcpy((uint8_t*)flash_get_settings() + 28, old, 4);
    flash_save(flash_get_settings());
    settle_and_reboot();
    check_settings("old unpacked record gives the defaults", 0, 2, 2, 2);

    fprintf(stdout, "%d checks, %d failed\n%s\n", checks, failures, failures ? "FAILED" : "ALL PASS");
    return failures != 0;
}
