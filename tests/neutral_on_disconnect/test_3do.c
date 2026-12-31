#include <string.h>
#include "3do_device.h"
#include "3do_buttons.h"
#include "3do_keyboard.h"
#include "core/router/router.h"
#include "core/services/profiles/profile.h"
#include "check.h"

uint8_t current_reports[MAX_PLAYERS][9];
uint8_t report_sizes[MAX_PLAYERS];
volatile bool device_attached[MAX_PLAYERS];
uint8_t max_usb_controller;
static tdo_output_mode_t output_mode;
tdo_output_mode_t tdo_get_output_mode(void) { return output_mode; }
static uint32_t last_p0_buttons;
static volatile bool kb_advance_needed[MAX_PLAYERS] = {true, true, true, true, true, true, true, true};
// Interrupt masking, in case the report code uses it: nothing to mask on the host.
static inline uint32_t save_and_disable_interrupts(void) { return 0; }
static inline void restore_interrupts(uint32_t s) { (void)s; }
#include "tdo_done.inc"
#include "tdo_new.inc"
#include "tdo_store.inc"
#include "tdo_map.inc"
#include "tdo_report.inc"

static const profile_t plain = { .name = "Default" };
static const profile_set_t set = { .profiles = &plain, .profile_count = 1 };
static const profile_config_t cfg = { .output_profiles = { [OUTPUT_TARGET_3DO] = &set } };

static void task(void) { for (int i = 0; i < MAX_PLAYERS; i++) update_3do_report(i); }
static void setup(void) {
    router_config_t rc = { .mode = ROUTING_MODE_SIMPLE, .merge_mode = MERGE_ALL,
                           .max_players_per_output = { [OUTPUT_TARGET_3DO] = MAX_PLAYERS } };
    player_config_t pc = { .slot_mode = PLAYER_SLOT_SHIFT, .max_slots = MAX_PLAYERS, .auto_assign_on_press = 1 };
    router_init(&rc);
    router_add_route(INPUT_SOURCE_USB_HOST, OUTPUT_TARGET_3DO, 0);
    players_init_with_config(&pc);
    profile_init(&cfg);
    router_reset_outputs(); task();  // swallow anything the previous case left
    memset(current_reports, 0xFF, sizeof current_reports);
    memset(report_sizes, 0, sizeof report_sizes);
    for (int i = 0; i < MAX_PLAYERS; i++) { device_attached[i] = false; kb_advance_needed[i] = true; }
    max_usb_controller = 0;
    output_mode = TDO_MODE_NORMAL;
}
static input_event_t ev(uint8_t addr, input_device_type_t type, uint32_t buttons) {
    input_event_t e; init_input_event(&e);
    e.dev_addr = addr; e.type = type; e.transport = INPUT_TRANSPORT_USB; e.buttons = buttons;
    return e;
}
static void send(input_event_t e) { router_submit_input(&e); task(); }
static void usb_unplug(uint8_t a) { remove_players_by_address(a, -1); task(); }
static void bt_drop(uint8_t a) { router_device_disconnected(a, 0); remove_players_by_address(a, 0); task(); }
static int word(int i) { return current_reports[i][0] | current_reports[i][1] << 8; }
static int idle_pad(void) { _3do_joypad_report r = new_3do_joypad_report(); int w = 0; memcpy(&w, &r, 2); return w; }
static int held_a(void) {
    _3do_joypad_report r = new_3do_joypad_report(); int w = 0;
    map_usbr_to_3do_joypad(&r, TDO_BUTTON_A); memcpy(&w, &r, 2); return w;
}
static int idle_silly(void) { _3do_silly_report r = new_3do_silly_report(); int w = 0; memcpy(&w, &r, 2); return w; }

// PBUS polls: collect the PS/2 bytes the console would read.
static int polls(uint8_t* out, int n) {
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (current_reports[0][1]) out[k++] = current_reports[0][1];
        report_done(0); task();
    }
    return k;
}

int main(void) {
    void (*leave[])(uint8_t) = { usb_unplug, bt_drop };
    for (int l = 0; l < 2; l++) {
        setup();
        send(ev(1, INPUT_TYPE_GAMEPAD, TDO_BUTTON_A | JP_BUTTON_DU));
        check("pad held", word(0) != idle_pad(), 1);
        int held = word(0); task();
        check("pad held, no new input", word(0), held);
        leave[l](1);
        check("pad gone: neutral", word(0), idle_pad());
        check("pad gone: slot size", report_sizes[0], 2);
        check("pad gone: combo buttons cleared", last_p0_buttons, 0);
        for (int i = 1; i < MAX_PLAYERS; i++) {
            check("unused slot stays off the bus", report_sizes[i], 0);
            check("unused slot not attached", device_attached[i], 0);
        }
        check("bus controller count", max_usb_controller, 1);

        setup();
        input_event_t m = ev(1, INPUT_TYPE_MOUSE, JP_BUTTON_B1); m.delta_x = 5; m.delta_y = -3;
        send(m); report_done(0);
        check("mouse button held", current_reports[0][1] & 0xF0, 0x80);
        leave[l](1);
        check("mouse gone: still a mouse", current_reports[0][0], 0x49);
        check("mouse gone: size", report_sizes[0], 4);
        check("mouse gone: released, no motion",
              current_reports[0][1] | current_reports[0][2] | current_reports[0][3], 0);

        setup(); output_mode = TDO_MODE_SILLY;
        send(ev(1, INPUT_TYPE_GAMEPAD, JP_BUTTON_S2));
        check("silly start held", word(0) != idle_silly(), 1);
        leave[l](1);
        check("silly gone: neutral", word(0), idle_silly());

        setup();
        input_event_t k = ev(1, INPUT_TYPE_KEYBOARD, 0);
        k.keys = 0x04; k.kb_keys[0] = 0x04;  // A
        send(k);
        uint8_t b[64]; int n = polls(b, 12);
        check("keyboard: A down reached the bus", n > 0 && b[n - 1] == 0x1C, 1);
        leave[l](1);
        n = polls(b, 12);
        check("keyboard gone: two release bytes", n, 2);
        check("keyboard gone: F0", n > 0 ? b[0] : 0, 0xF0);
        check("keyboard gone: 1C", n > 1 ? b[1] : 0, 0x1C);
        memset(b, 0, sizeof b); check("keyboard gone: then idle", polls(b, 6), 0);

        // A pad, then a mouse, then a keyboard again on the same slot.
        send(ev(2, INPUT_TYPE_GAMEPAD, TDO_BUTTON_A));
        check("pad after keyboard: is a pad", report_sizes[0], 2);
        check("pad after keyboard: button held", word(0), held_a());
        leave[l](2);
        check("pad after keyboard gone: neutral", word(0), idle_pad());
        k.dev_addr = 3; send(k);
        check("keyboard after pad: is a keyboard", current_reports[0][0], 0x4B);
        n = polls(b, 12);
        check("keyboard after pad: starts with AA", n > 0 ? b[0] : 0, 0xAA);
        check("keyboard after pad: A down", n > 1 ? b[1] : 0, 0x1C);
        check("keyboard after pad: nothing else", n, 2);
        leave[l](3); polls(b, 12);
        send(ev(4, INPUT_TYPE_MOUSE, JP_BUTTON_B1));
        check("mouse after keyboard: is a mouse", current_reports[0][0], 0x49);
        check("mouse after keyboard: button held", current_reports[0][1] & 0xF0, 0x80);
    }
    return done("3do");
}
