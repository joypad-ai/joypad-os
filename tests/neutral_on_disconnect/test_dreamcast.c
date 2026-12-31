#include <string.h>
#include "core/router/router.h"
#include "core/services/players/manager.h"
#include "native/device/dreamcast/dreamcast_device.h"
#include "check.h"

static volatile dc_controller_state_t dc_state[MAX_PLAYERS];
#include "dc_report.inc"

static void setup(player_slot_mode_t slots) {
    router_config_t rc = { .mode = ROUTING_MODE_MERGE, .merge_mode = MERGE_BLEND,
                           .max_players_per_output = { [OUTPUT_TARGET_DREAMCAST] = 1 } };
    player_config_t pc = { .slot_mode = slots, .max_slots = 4, .auto_assign_on_press = 1 };
    router_init(&rc);
    router_add_route(INPUT_SOURCE_USB_HOST, OUTPUT_TARGET_DREAMCAST, 0);
    players_init_with_config(&pc);
}
static void pad(uint8_t addr, uint32_t buttons, uint8_t lx, uint8_t l2) {
    input_event_t e; init_input_event(&e);
    e.dev_addr = addr; e.type = INPUT_TYPE_GAMEPAD; e.transport = INPUT_TRANSPORT_USB;
    e.buttons = buttons; e.analog[ANALOG_LX] = lx; e.analog[ANALOG_L2] = l2;
    router_submit_input(&e);
    dreamcast_update_output();
}
static void usb_unplug(uint8_t addr) { remove_players_by_address(addr, -1); }
static void bt_drop(uint8_t addr) { router_device_disconnected(addr, 0); remove_players_by_address(addr, 0); }

static void expect(const char* what, uint16_t pressed, uint8_t lx, uint8_t lt) {
    char s[96];
    snprintf(s, sizeof s, "%s: buttons", what); check(s, (uint16_t)~dc_state[0].buttons, pressed);
    snprintf(s, sizeof s, "%s: stick x", what); check(s, dc_state[0].joy_x, lx);
    snprintf(s, sizeof s, "%s: left trigger", what); check(s, dc_state[0].lt, lt);
}

int main(void) {
    player_slot_mode_t modes[] = { PLAYER_SLOT_FIXED, PLAYER_SLOT_SHIFT };
    for (int m = 0; m < 2; m++) {
        void (*leave[])(uint8_t) = { usb_unplug, bt_drop };
        for (int l = 0; l < 2; l++) {
            setup(modes[m]);
            pad(1, JP_BUTTON_B1 | JP_BUTTON_DU, 255, 200);
            expect("held", DC_BTN_A | DC_BTN_UP, 255, 200);
            dreamcast_update_output();
            expect("held, no new input", DC_BTN_A | DC_BTN_UP, 255, 200);
            leave[l](1); dreamcast_update_output();
            expect(l ? "last pad drops (BT)" : "last pad unplugged (USB)", 0, 128, 0);
            pad(2, JP_BUTTON_B2, 128, 0);
            expect("next pad", DC_BTN_B, 128, 0);
            usb_unplug(2);
        }
        // Two pads blended: the one that stays keeps its buttons, the other's go.
        setup(modes[m]);
        pad(1, JP_BUTTON_B1, 255, 0);
        pad(2, JP_BUTTON_B2, 128, 90);
        expect("two pads", DC_BTN_A | DC_BTN_B, 255, 90);
        bt_drop(1); dreamcast_update_output();
        expect("first of two drops (BT)", DC_BTN_B, 128, 90);
        usb_unplug(2);
    }
    return done("dreamcast");
}
