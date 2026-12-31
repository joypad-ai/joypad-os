// Host test: a debounced flash_save() must survive a deliberate reboot that
// comes before the 5 s debounce has run out. Runs the real flash.c on a RAM
// "flash".
//
// Build and run from this directory:
//   cc -std=gnu11 -Istubs -I../../src test_flash_flush.c -o test_flash_flush && ./test_flash_flush
// Prints "ALL PASS" and exits 0 when every check holds.

#include <stdio.h>
static int quiet(const char* f, ...) { (void)f; return 0; }
#define printf quiet
#include "core/services/storage/flash.c"
#undef printf

uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
uint64_t fake_time_us;

static int failures;
#define CHECK(what, got, want) do { int g_ = (got), w_ = (want); \
    printf("%s %-58s got %d want %d\n", g_ == w_ ? "ok  " : "FAIL", what, g_, w_); \
    failures += g_ != w_; } while (0)

static void boot(void)
{
    runtime_settings_loaded = false;
    flash_init();
}

// What cmd_profile_save() does: edit the live settings, then flash_save().
static void save_profile(const char* name)
{
    flash_t* s = flash_get_settings();
    custom_profile_init(&s->profiles[0], name);
    s->profiles[0].button_map[0] = 2;
    s->custom_profile_count = 1;
    flash_save(s);
}

int main(void)
{
    memset(fake_flash, 0xFF, sizeof(fake_flash));
    boot();

    save_profile("first");
    fake_time_us += 1000000;
    flash_task();
    CHECK("1 s after saving, still waiting", flash_has_pending_write(), 1);
    flash_flush();
    CHECK("nothing left waiting after the flush", flash_has_pending_write(), 0);
    boot();
    CHECK("profile is there after the reboot", flash_get_settings()->custom_profile_count, 1);
    CHECK("its name", strcmp(flash_get_settings()->profiles[0].name, "first"), 0);
    CHECK("its remap", flash_get_settings()->profiles[0].button_map[0], 2);

    uint32_t writes = flash_get_write_count();
    flash_flush();
    CHECK("flush with nothing waiting writes nothing", flash_get_write_count() - writes, 0);

    save_profile("second");
    flash_flush();
    fake_time_us += 6000000;
    flash_task();
    CHECK("the debounce does not write it a second time", flash_get_write_count() - writes, 1);

    // Enough saves to fill both journal sectors and force an erase.
    int lost = 0;
    for (int i = 0; i < 40; i++) {
        char name[8];
        snprintf(name, sizeof(name), "p%d", i);
        save_profile(name);
        flash_flush();
        boot();
        lost += strcmp(flash_get_settings()->profiles[0].name, name) != 0;
    }
    CHECK("saves lost over 40 save + reboot rounds", lost, 0);

    save_profile("old");
    flash_factory_reset();
    flash_flush();
    boot();
    CHECK("a flush after factory reset does not bring it back",
          flash_get_settings()->custom_profile_count, 0);

    printf(failures ? "%d FAILED\n" : "ALL PASS\n", failures);
    return failures != 0;
}
