// Host test: a custom profile's turbo must keep pulsing while a pad that only
// reports on change holds the button. Runs the real router.c and manager.c.
//
// Build and run from the repo root:
//   cc -std=gnu11 -DDISABLE_USB_HOST '-D__not_in_flash_func(f)=f' \
//      -Itests/custom_turbo/stubs -Isrc -Isrc/core/router -Isrc/core/services/players \
//      tests/custom_turbo/test_custom_turbo.c src/core/router/router.c \
//      src/core/services/players/manager.c -o /tmp/test_custom_turbo && /tmp/test_custom_turbo

#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "core/router/router.h"
#include "core/buttons.h"
#include "core/services/players/feedback.h"
#include "core/services/players/manager.h"
#include "core/services/profiles/profile.h"
#include "core/services/profiles/profile_indicator.h"
#include "core/services/profiles/runtime_profile.h"
#include "core/services/storage/flash.h"
#include "platform/platform.h"

// --- everything router.c / manager.c call outside themselves ---------------
static uint32_t now_ms;
static custom_profile_t profile;
static bool profile_on, mapping;

uint32_t platform_time_ms(void) { return now_ms; }
uint32_t apply_socd(uint32_t b, socd_mode_t m, uint8_t p) { (void)m; (void)p; return b; }
uint32_t custom_profile_apply_buttons(const custom_profile_t* p, uint32_t b) { (void)p; return b; }
const custom_profile_t* flash_get_active_custom_profile(void) { return profile_on ? &profile : NULL; }
const runtime_overlay_t* flash_get_overlay(void) { return NULL; }
bool flash_load(flash_t* s) { (void)s; return false; }
void flash_set_dpad_mode(uint8_t m) { (void)m; }
void flash_set_shoulder_swap(uint8_t on) { (void)on; }
uint8_t profile_autofire_rate_ms(uint8_t i) { return i ? 66 : 0; }   // 15 Hz
void profile_cycle_next(output_target_t o, bool w) { (void)o; (void)w; }
void profile_cycle_prev(output_target_t o, bool w) { (void)o; (void)w; }
void runtime_profile_check_combo(uint32_t b, uint8_t l2, uint8_t r2) { (void)b; (void)l2; (void)r2; }
void runtime_profile_init(const runtime_profile_config_t* c) { (void)c; }
bool runtime_profile_is_mapping(void) { return mapping; }
void feedback_init(void) {}
void feedback_set_led_player(uint8_t i, uint8_t n) { (void)i; (void)n; }
void profile_indicator_init(void) {}
void profile_indicator_task(void) {}

#ifdef NO_TURBO_TASK   // to run the test against a tree without the fix
static void router_turbo_task(bool bluetooth) { (void)bluetooth; }
#endif

// --- harness ----------------------------------------------------------------
#define USB INPUT_TRANSPORT_USB
#define BLE INPUT_TRANSPORT_BT_BLE
#define B1  JP_BUTTON_B1
#define B2  JP_BUTTON_B2

static uint32_t out_buttons;
static int presses, dx_total;
static uint8_t out_lx;

static void consume(void) {
    const input_event_t* e = router_get_output(OUTPUT_TARGET_USB_DEVICE, 0);
    if (!e) return;
    if ((e->buttons & B1) && !(out_buttons & B1)) presses++;
    out_buttons = e->buttons;
    out_lx = e->analog[ANALOG_LX];
    dx_total += e->delta_x;
}

static input_event_t make(uint8_t addr, input_transport_t t, uint32_t buttons) {
    input_event_t e;
    init_input_event(&e);
    e.dev_addr = addr;
    e.instance = 0;
    e.type = INPUT_TYPE_GAMEPAD;
    e.transport = t;
    e.buttons = buttons;
    return e;
}
static void submit(input_event_t e) { router_submit_input(&e); consume(); }
static void send(uint8_t addr, input_transport_t t, uint32_t buttons) { submit(make(addr, t, buttons)); }

// Run the loop with no reports from any pad; returns B1 presses seen.
static int quiet(int ms, bool main_loop, bool bt_task) {
    presses = 0;
    for (int i = 0; i < ms; i++) {
        now_ms++;
        if (main_loop) router_turbo_task(false);
        if (bt_task) router_turbo_task(true);
        consume();
    }
    return presses;
}
static bool rate_ok(int n) { return n >= 14 && n <= 16; }   // 15 Hz for 1 s

// --- cases: each runs in its own process, starting in an "on" phase ----------
static bool quiet_usb(void)     { send(1, USB, B1); return rate_ok(quiet(1000, true, false)); }
static bool release(void)       { send(1, USB, B1); quiet(200, true, false); send(1, USB, 0);
                                  return !(out_buttons & B1) && quiet(500, true, true) == 0; }
static bool first_press_off(void) { now_ms += 40; send(1, USB, B1); return rate_ok(quiet(1000, true, false)); }
static bool later_press_off(void) { send(1, USB, B2); send(1, USB, 0); now_ms += 40; send(1, USB, B1);
                                  return rate_ok(quiet(1000, true, false)); }
static bool bt_not_main(void)   { send(1, BLE, B1); return (out_buttons & B1) && quiet(1000, true, false) == 0; }
static bool bt_task(void)       { send(1, BLE, B1); return rate_ok(quiet(1000, false, true)); }
static bool usb_not_bt(void)    { send(1, USB, B1); return (out_buttons & B1) && quiet(1000, false, true) == 0; }
static bool non_turbo(void)     { send(1, USB, B2); return quiet(500, true, true) == 0 && (out_buttons & B2); }
static bool neighbour(void) {
    send(1, USB, B1 | B2);
    bool ok = out_buttons & B2;
    for (int i = 0; i < 500; i++) { quiet(1, true, false); ok = ok && (out_buttons & B2); }
    return ok;
}
static bool usb_unplug(void) {                  // the router is not told about these
    send(1, USB, B1);
    quiet(5, true, false);
    remove_players_by_address(1, -1);
    return quiet(1000, true, false) == 0 && find_player_index(1, 0) < 0;
}
static bool bt_disconnect(void) {
    send(1, BLE, B1);
    router_device_disconnected(1, 0);
    return quiet(1000, false, true) == 0 && !(out_buttons & B1);
}
static bool profile_off(void) {
    now_ms += 40;
    send(1, USB, B2); send(1, USB, B1);
    if (out_buttons & B1) return false;         // must start in the off phase
    profile_on = false;
    quiet(100, true, false);
    return (out_buttons & B1) && quiet(500, true, false) == 0;
}
static bool release_in_remap(void) {
    send(1, USB, B1);
    quiet(200, true, false);
    mapping = true;  send(1, USB, 0);
    mapping = false;
    return quiet(500, true, false) == 0;
}
static bool mouse_once(void) {
    input_event_t m = make(1, USB, B1);
    m.type = INPUT_TYPE_MOUSE;
    m.delta_x = 5;
    submit(m);
    return rate_ok(quiet(1000, true, false)) && dx_total == 5;
}
static bool streaming(void) {                   // 1 kHz pad: same rate as before
    int n = 0;
    for (int i = 0; i < 1000; i++) {
        now_ms++;
        presses = 0;
        send(1, USB, B1);
        router_turbo_task(false);
        consume();
        n += presses;
    }
    return rate_ok(n);
}
static bool two_pads(void) {                    // merge mode only
    send(1, USB, B1);
    input_event_t stick = make(2, USB, 0);
    stick.analog[ANALOG_LX] = 0;
    submit(stick);
    return rate_ok(quiet(1000, true, false)) && out_lx == 0;
}

static const struct { const char* name; bool (*run)(void); bool merge_only; } cases[] = {
    { "quiet USB pad pulses at 15 Hz", quiet_usb },
    { "release stops it", release },
    { "a pad's very first press, in the off phase, pulses", first_press_off },
    { "a later press in the off phase pulses", later_press_off },
    { "Bluetooth task pulses a Bluetooth pad", bt_task },
    { "main loop leaves Bluetooth pads alone", bt_not_main },
    { "Bluetooth task leaves USB pads alone", usb_not_bt },
    { "a non-turbo button stays held", non_turbo },
    { "B2 held next to a turbo B1 never drops", neighbour },
    { "a pad unplugged from USB stops, and is not registered again", usb_unplug },
    { "a Bluetooth disconnect stops it", bt_disconnect },
    { "profile switched off mid-hold leaves the button plainly held", profile_off },
    { "a release during a live remap is not missed", release_in_remap },
    { "mouse movement is delivered once", mouse_once },
    { "a streaming pad is not affected", streaming },
    { "pad 1 pulses while pad 2's stick stays put", two_pads, true },
};

static bool run_case(bool (*fn)(void), routing_mode_t mode) {
    pid_t pid = fork();
    if (pid == 0) {
        if (!freopen("/dev/null", "w", stdout)) _exit(2);   // router/manager logging
        router_config_t c = {
            .mode = mode, .merge_mode = MERGE_BLEND,
            .max_players_per_output = { [OUTPUT_TARGET_USB_DEVICE] = 4 },
            .merge_all_inputs = (mode == ROUTING_MODE_MERGE),
        };
        players_init();
        router_init(&c);
        router_add_route(INPUT_SOURCE_USB_HOST, OUTPUT_TARGET_USB_DEVICE, 0);
        profile.left_stick_sens = profile.right_stick_sens = 100;
        profile.autofire_rate = 3;
        custom_profile_turbo_set(&profile, 0, true);        // B1
        profile_on = true;
        now_ms = 66000;
        _exit(fn() ? 0 : 1);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    int failed = 0, total = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        for (int merge = cases[i].merge_only; merge < 2; merge++) {
            bool ok = run_case(cases[i].run, merge ? ROUTING_MODE_MERGE : ROUTING_MODE_SIMPLE);
            printf("%s  %-6s  %s\n", ok ? "ok  " : "FAIL", merge ? "merge" : "simple", cases[i].name);
            total++;
            failed += !ok;
        }
    }
    printf("%d of %d passed\n", total - failed, total);
    return failed != 0;
}
