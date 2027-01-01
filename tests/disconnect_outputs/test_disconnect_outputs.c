#include <string.h>
#include "core/buttons.h"
#include "core/router/router.h"
#include "core/services/players/manager.h"
#include "check.h"

// BLE is polled, USB is pushed through a tap, as in the universal and usb2ble apps.
#define BLE OUTPUT_TARGET_BLE_PERIPHERAL
#define USB OUTPUT_TARGET_USB_DEVICE
#define OTHER OUTPUT_TARGET_GAMECUBE  // never routed
static input_event_t ble[2], usb[2];
static int usb_calls, other_calls;
static void usb_tap(output_target_t o, uint8_t p, const input_event_t* e) { (void)o; usb_calls++; if (p < 2) usb[p] = *e; }
static void other_tap(output_target_t o, uint8_t p, const input_event_t* e) { (void)o; (void)p; (void)e; other_calls++; }
static void poll(void) {
    for (int i = 0; i < 2; i++) {
        const input_event_t* e = router_get_output(BLE, i);
        if (e) ble[i] = *e;
    }
}
static void setup(routing_mode_t mode, merge_mode_t merge, int ble_first) {
    router_config_t rc = { .mode = mode, .merge_mode = merge,
                           .max_players_per_output = { [BLE] = 2, [USB] = 2, [OTHER] = 2 } };
    player_config_t pc = { .slot_mode = PLAYER_SLOT_FIXED, .max_slots = 4, .auto_assign_on_press = 1 };
    router_init(&rc);
    router_set_active_outputs(0, 0);
    router_add_route(INPUT_SOURCE_USB_HOST, ble_first ? BLE : USB, 0);
    router_add_route(INPUT_SOURCE_USB_HOST, ble_first ? USB : BLE, 0);
    router_add_route(INPUT_SOURCE_BLE_CENTRAL, USB, 0);  // repeated output
    router_set_tap(USB, usb_tap);
    router_set_tap(OTHER, other_tap);
    players_init_with_config(&pc);
    router_reset_outputs(); poll();
    for (int i = 0; i < 2; i++) { init_input_event(&ble[i]); init_input_event(&usb[i]); }
    usb_calls = other_calls = 0;
}
static void pad(uint8_t addr, uint32_t buttons, uint8_t lx, uint8_t l2) {
    input_event_t e; init_input_event(&e);
    e.dev_addr = addr; e.type = INPUT_TYPE_GAMEPAD; e.transport = INPUT_TRANSPORT_BT_BLE;
    e.buttons = buttons; e.analog[ANALOG_LX] = lx; e.analog[ANALOG_L2] = l2;
    router_submit_input(&e); poll();
}
static void drop(uint8_t a) { router_device_disconnected(a, 0); remove_players_by_address(a, 0); poll(); }
static void both(const char* what, int slot, uint32_t buttons, int lx, int l2) {
    char s[120]; const input_event_t* e[2] = { &ble[slot], &usb[slot] };
    for (int i = 0; i < 2; i++) {
        snprintf(s, sizeof s, "%s: %s buttons", what, i ? "USB" : "BLE"); check(s, e[i]->buttons, buttons);
        snprintf(s, sizeof s, "%s: %s stick", what, i ? "USB" : "BLE"); check(s, e[i]->analog[ANALOG_LX], lx);
        snprintf(s, sizeof s, "%s: %s trigger", what, i ? "USB" : "BLE"); check(s, e[i]->analog[ANALOG_L2], l2);
    }
}
enum { A = JP_BUTTON_B1, B = JP_BUTTON_B2 };

int main(void) {
    for (int first = 0; first < 2; first++) {
        // One pad, dropped mid-press.
        setup(ROUTING_MODE_MERGE, MERGE_BLEND, first);
        pad(1, A, 255, 200);
        both("held", 0, A, 255, 200);
        usb_calls = 0; drop(1);
        both("only pad dropped", 0, 0, 128, 0);
        check("only pad dropped: USB told once", usb_calls, 1);
        check("unrouted output not told", other_calls, 0);

        // Two pads: what the other one holds stays held.
        setup(ROUTING_MODE_MERGE, MERGE_BLEND, first);
        pad(1, A, 255, 200); pad(2, B, 128, 90);
        both("two held", 0, A | B, 255, 200);
        drop(1);
        both("first of two dropped", 0, B, 128, 90);
        drop(2);
        both("second dropped", 0, 0, 128, 0);

        // Latest-wins merge.
        setup(ROUTING_MODE_MERGE, MERGE_ALL, first);
        pad(1, A, 255, 200); drop(1);
        both("merge all, dropped", 0, 0, 128, 0);

        // Broadcast to chosen outputs: only the departed player's slot clears.
        setup(ROUTING_MODE_BROADCAST, MERGE_BLEND, first);
        output_target_t outs[] = { first ? BLE : USB, first ? USB : BLE };
        router_set_active_outputs(outs, 2);
        pad(1, A, 255, 200); pad(2, B, 0, 90);
        drop(1);
        both("broadcast: player 1 cleared", 0, 0, 128, 0);
        both("broadcast: player 2 kept", 1, B, 0, 90);

        // Simple mode only ever uses the first route's output.
        setup(ROUTING_MODE_SIMPLE, MERGE_BLEND, first);
        pad(1, A, 255, 200);
        input_event_t* used = first ? ble : usb;
        check("simple: held", used[0].buttons, A);
        usb_calls = 0; drop(1);
        check("simple: cleared", used[0].buttons, 0);
        check("simple: second output left alone", usb_calls, !first);
    }
    return done("disconnect_outputs");
}
