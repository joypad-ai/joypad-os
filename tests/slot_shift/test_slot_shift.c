#include <string.h>
#include "core/buttons.h"
#include "core/router/router.h"
#include "core/services/players/manager.h"
#include "check.h"

#define OUT OUTPUT_TARGET_3DO
#define SLOTS 5
static input_event_t seen[SLOTS];  // what an output driver holds per slot
static int fresh[SLOTS];
static void poll(void) {
    for (int i = 0; i < SLOTS; i++) {
        const input_event_t* e = router_get_output(OUT, i);
        fresh[i] = e != NULL;
        if (e) seen[i] = *e;
    }
}
static void setup(routing_mode_t mode, player_slot_mode_t slots) {
    router_config_t rc = { .mode = mode, .merge_mode = MERGE_BLEND,
                           .max_players_per_output = { [OUT] = SLOTS } };
    player_config_t pc = { .slot_mode = slots, .max_slots = SLOTS, .auto_assign_on_press = 1 };
    router_init(&rc);
    router_add_route(INPUT_SOURCE_USB_HOST, OUT, 0);
    players_init_with_config(&pc);
    router_reset_outputs(); poll();
    for (int i = 0; i < SLOTS; i++) init_input_event(&seen[i]);
}
static void send(uint8_t addr, int8_t inst, input_device_type_t type, uint32_t buttons, int dx) {
    input_event_t e; init_input_event(&e);
    e.dev_addr = addr; e.instance = inst; e.type = type; e.transport = INPUT_TRANSPORT_USB;
    e.buttons = buttons; e.delta_x = dx; e.delta_wheel = dx;
    router_submit_input(&e); poll();
}
static void pad(uint8_t addr, uint32_t buttons) { send(addr, 0, INPUT_TYPE_GAMEPAD, buttons, 0); }
static void usb_unplug(uint8_t a) { remove_players_by_address(a, -1); poll(); }
static void bt_drop(uint8_t a) { router_device_disconnected(a, 0); remove_players_by_address(a, 0); poll(); }

enum { A = JP_BUTTON_B1, B = JP_BUTTON_B2, C = JP_BUTTON_B3, D = JP_BUTTON_B4 };

int main(void) {
    void (*leave[])(uint8_t) = { usb_unplug, bt_drop };
    for (int l = 0; l < 2; l++) {
        // First of three leaves: the other two move up with what they hold.
        setup(ROUTING_MODE_SIMPLE, PLAYER_SLOT_SHIFT);
        pad(1, A); pad(2, B); pad(3, C);
        leave[l](1);
        check("first leaves: slot 1", seen[0].buttons, B);
        check("first leaves: slot 2", seen[1].buttons, C);
        check("first leaves: slot 3 empty", seen[2].buttons, 0);
        check("first leaves: slot 4 untouched", fresh[3], 0);
        pad(2, 0); pad(3, 0);
        check("then all released", seen[0].buttons | seen[1].buttons | seen[2].buttons, 0);

        // Middle and last.
        setup(ROUTING_MODE_SIMPLE, PLAYER_SLOT_SHIFT);
        pad(1, A); pad(2, B); pad(3, C);
        leave[l](2);
        check("middle leaves: slot 1 kept", seen[0].buttons, A);
        check("middle leaves: slot 1 not republished", fresh[0], 0);
        check("middle leaves: slot 2", seen[1].buttons, C);
        check("middle leaves: slot 3 empty", seen[2].buttons, 0);
        leave[l](3);
        check("last leaves: slot 1 kept", seen[0].buttons, A);
        check("last leaves: slot 2 empty", seen[1].buttons, 0);

        // A mouse moves up without repeating its last movement.
        setup(ROUTING_MODE_SIMPLE, PLAYER_SLOT_SHIFT);
        pad(1, A); send(2, 0, INPUT_TYPE_MOUSE, B, 7);
        leave[l](1);
        check("mouse moved: type", seen[0].type, INPUT_TYPE_MOUSE);
        check("mouse moved: button", seen[0].buttons, B);
        check("mouse moved: no repeated motion", seen[0].delta_x | seen[0].delta_wheel, 0);
        check("mouse moved: old slot released", seen[1].buttons, 0);
        check("mouse moved: old slot keeps its type", seen[1].type, INPUT_TYPE_MOUSE);

        // MERGE publishes everything in slot 0, whatever the player number.
        setup(ROUTING_MODE_MERGE, PLAYER_SLOT_SHIFT);
        pad(1, 0); pad(2, B);
        leave[l](1);
        check("merge: remaining pad still held", seen[0].buttons, B);

        // FIXED slots don't move.
        setup(ROUTING_MODE_SIMPLE, PLAYER_SLOT_FIXED);
        pad(1, A); pad(2, B);
        leave[l](1);
        check("fixed: slot 2 stays", seen[1].buttons, B);
        check("fixed: slot 2 not republished", fresh[1], 0);
    }

    // One USB device holding two slots (a two-pad adapter) goes at once.
    setup(ROUTING_MODE_SIMPLE, PLAYER_SLOT_SHIFT);
    send(1, 0, INPUT_TYPE_GAMEPAD, A, 0); send(1, 1, INPUT_TYPE_GAMEPAD, B, 0); pad(2, C); pad(3, D);
    usb_unplug(1);
    check("adapter leaves: slot 1", seen[0].buttons, C);
    check("adapter leaves: slot 2", seen[1].buttons, D);
    check("adapter leaves: slots 3-4 empty", seen[2].buttons | seen[3].buttons, 0);
    usb_unplug(2); usb_unplug(3);
    check("everyone gone: neutral", seen[0].buttons | seen[1].buttons, 0);
    return done("slot_shift");
}
