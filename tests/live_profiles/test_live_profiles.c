// Host test: PROFILE.SELECT and PROFILE.APPLY must change the profile the
// router uses, and PROFILE.DELETE must not swap it for another one, on every
// platform's storage backend. See run.sh.
#include <stdio.h>
static int quiet(const char* f, ...) { (void)f; return 0; }
#define printf quiet
#include BACKEND
#undef printf

uint8_t fake_flash[PICO_FLASH_SIZE_BYTES];
uint64_t fake_time_us;
uint32_t platform_time_ms(void) { return 1000; }

// What the two handlers need from the rest of cdc_commands.c and profile.c.
#define BUILTINS 2
static char response_buf[256];
static int cmd_index, builtin_active;
static int json_get_int(const char* j, const char* k, int* v) { (void)j; (void)k; *v = cmd_index; return 1; }
static void send_error(const char* e) { (void)e; }
static void send_ok(void) {}
static bool is_builtin_profile(int i) { return i < 2; }
static void send_json(const char* e) { (void)e; }
static uint8_t get_builtin_count(void) { return BUILTINS; }
static uint8_t get_total_count(void) { return BUILTINS + flash_get_settings()->custom_profile_count; }
static int unified_to_custom_index(int i) { return i - BUILTINS; }
static int get_profile_target(void) { return 0; }
static void profile_select_active(int t, uint8_t i) { (void)t; builtin_active = i; }
static const char* profile_get_name(int t, uint8_t i) { (void)t; (void)i; return "builtin"; }
#include "select.inc"
#include "delete.inc"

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

static void delete_unified(int i) { cmd_index = i; cmd_profile_delete(""); }

// Three customs mapping the first button to 5, 6 and 7, with custom `saved`
// as the boot default and no live override.
static void three_customs(uint8_t saved)
{
    flash_t* s = flash_get_settings();
    for (int i = 0; i < 3; i++) {
        custom_profile_init(&s->profiles[i], "c");
        s->profiles[i].button_map[0] = (uint8_t)(5 + i);
    }
    s->custom_profile_count = 3;
    flash_set_active_profile_index(saved);
}

static void test_delete(void)
{
    flash_t* s = flash_get_settings();

    three_customs(0);
    select_unified(BUILTINS + 1);
    delete_unified(BUILTINS);
    CHECK("DELETE below the selected profile keeps it", live(), 6);
    CHECK("its reported index moves down", flash_get_active_profile_index(), 1);
    CHECK("the boot default stays on built-in", s->active_profile_index, 0);

    three_customs(0);
    select_unified(BUILTINS + 1);
    delete_unified(BUILTINS + 1);
    CHECK("DELETE of the selected profile leaves none active", live(), -1);

    three_customs(0);
    select_unified(BUILTINS + 1);
    delete_unified(BUILTINS + 2);
    CHECK("DELETE above the selected profile changes nothing", live(), 6);

    three_customs(3);
    select_unified(BUILTINS + 1);
    delete_unified(BUILTINS);
    CHECK("SELECT and boot default both move: live", live(), 6);
    CHECK("SELECT and boot default both move: saved", s->active_profile_index, 2);

    three_customs(2);
    select_unified(BUILTINS + 1);
    delete_unified(BUILTINS);
    CHECK("same profile selected and saved: live", live(), 6);
    CHECK("same profile selected and saved: saved", s->active_profile_index, 1);

    three_customs(2);
    select_unified(0);
    delete_unified(BUILTINS);
    CHECK("a selected built-in stays selected", live(), -1);

    three_customs(2);
    delete_unified(BUILTINS);
    CHECK("no SELECT: the saved profile follows", live(), 6);
    CHECK("no SELECT: none is created", ephemeral_active_idx, -1);

    custom_profile_t a;
    custom_profile_init(&a, "live");
    a.button_map[0] = 9;
    three_customs(0);
    select_unified(BUILTINS + 1);
    flash_apply_ephemeral_profile(&a);
    delete_unified(BUILTINS);
    CHECK("DELETE keeps the applied map", live(), 9);
    flash_clear_ephemeral_profile();
    CHECK("and the selected profile under it", live(), 6);
}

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

    test_delete();

    printf("%d of %d checks pass\n", checks - failures, checks);
    return failures != 0;
}
