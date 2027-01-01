// Host test: PROFILE.SELECT and PROFILE.APPLY must change the profile the
// router uses, on every platform's storage backend. See run.sh.
#include <stdio.h>
static int quiet(const char* f, ...) { (void)f; return 0; }
#define printf quiet
#include BACKEND
#undef printf

uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
uint64_t fake_time_us;
uint32_t platform_time_ms(void) { return 1000; }

// What cmd_profile_select() needs from the rest of cdc_commands.c and profile.c.
#define BUILTINS 2
static char response_buf[256];
static int cmd_index, builtin_active;
static int json_get_int(const char* j, const char* k, int* v) { (void)j; (void)k; *v = cmd_index; return 1; }
static void send_error(const char* e) { (void)e; }
static void send_json(const char* e) { (void)e; }
static uint8_t get_builtin_count(void) { return BUILTINS; }
static uint8_t get_total_count(void) { return BUILTINS + flash_get_settings()->custom_profile_count; }
static int unified_to_custom_index(int i) { return i - BUILTINS; }
static int get_profile_target(void) { return 0; }
static void profile_select_active(int t, uint8_t i) { (void)t; builtin_active = i; }
static const char* profile_get_name(int t, uint8_t i) { (void)t; (void)i; return "builtin"; }
#include "select.inc"

static int failures, checks;
#define CHECK(what, got, want) do { int g_ = (got), w_ = (want); checks++; \
    if (g_ != w_) { failures++; printf("FAIL %s: got %d want %d\n", what, g_, w_); } } while (0)

// First button's remap in the profile the router would apply, -1 for none.
static int live(void)
{
    const custom_profile_t* p = flash_get_active_custom_profile();
    return p ? p->button_map[0] : -1;
}
static void select_unified(int i) { cmd_index = i; cmd_profile_select(""); }

int main(void)
{
    memset(fake_flash, 0xFF, sizeof(fake_flash));
    flash_init();
    flash_t* s = flash_get_settings();
    for (int i = 0; i < 2; i++) {
        custom_profile_init(&s->profiles[i], "c");
        s->profiles[i].button_map[0] = (uint8_t)(5 + i);
    }
    s->custom_profile_count = 2;
    CHECK("nothing selected", live(), -1);

    select_unified(BUILTINS);
    CHECK("SELECT custom 1", live(), 5);
    CHECK("SELECT custom 1, reported index", flash_get_active_profile_index(), 1);
    CHECK("SELECT leaves the boot default alone", s->active_profile_index, 0);
    select_unified(BUILTINS + 1);
    CHECK("SELECT custom 2", live(), 6);

    custom_profile_t a;
    custom_profile_init(&a, "live");
    a.button_map[0] = 9;
    flash_apply_ephemeral_profile(&a);
    CHECK("APPLY", live(), 9);
    flash_clear_ephemeral_profile();
    CHECK("CLEAR goes back to the selected profile", live(), 6);

    flash_apply_ephemeral_profile(&a);
    select_unified(BUILTINS);
    CHECK("SELECT drops APPLY", live(), 5);

    flash_apply_ephemeral_profile(&a);
    flash_set_active_profile_index(2);
    CHECK("SET drops SELECT and APPLY", live(), 6);
    CHECK("SET changes the boot default", s->active_profile_index, 2);

    select_unified(1);
    CHECK("SELECT built-in replaces the saved custom", live(), -1);
    CHECK("the built-in is active", builtin_active, 1);
    CHECK("the boot default is still custom 2", s->active_profile_index, 2);

    flash_apply_ephemeral_profile(&a);
    select_unified(0);
    CHECK("SELECT built-in drops APPLY", live(), -1);

    select_unified(BUILTINS);
    flash_set_active_profile_index_deferred(0);
    CHECK("the profile hotkey drops SELECT", live(), -1);

    printf("%d of %d checks pass\n", checks - failures, checks);
    return failures != 0;
}
