// A wireless receiver or adapter stays plugged in when one of its pads goes away.
// Whatever that pad was holding must be released, and other pads left alone.
#include <string.h>
#include "core/buttons.h"
#include "core/router/router.h"
#include "core/services/players/manager.h"
#include "check.h"
#define USB OUTPUT_TARGET_USB_DEVICE
enum { WIRELESS = 2, WIRED = 3, A = JP_BUTTON_B1, B = JP_BUTTON_B2, GUIDE = JP_BUTTON_A1 };
void xbox_mount(uint8_t, int); void xbox_on(uint8_t, uint8_t); void xbox_off(uint8_t, uint8_t);
void xbox_pad(uint8_t, uint8_t, uint8_t, uint8_t); void xbox_unmount(uint8_t); void xinput_task(void);
void gc_report(uint8_t, uint8_t, uint8_t, uint8_t);
void rf_button_b(void); void rf_link_lost(void);

static input_event_t usb;
static void tap(output_target_t o, uint8_t p, const input_event_t* e) { (void)o; if (p == 0) usb = *e; }
static int pads(void) { int n = 0; for (int i = 0; i < MAX_PLAYERS; i++) n += players[i].dev_addr != -1; return n; }
static void setup(routing_mode_t mode) {
    router_config_t rc = { .mode = mode, .merge_mode = MERGE_BLEND, .max_players_per_output = { [USB] = 1 } };
    player_config_t pc = { .slot_mode = PLAYER_SLOT_FIXED, .max_slots = 4, .auto_assign_on_press = 1 };
    router_init(&rc);
    router_add_route(INPUT_SOURCE_USB_HOST, USB, 0);
    router_set_tap(USB, tap);
    players_init_with_config(&pc);
    router_reset_outputs();
    init_input_event(&usb);
}
static void expect(const char* what, uint32_t buttons, int n) {
    char s[120];
    snprintf(s, sizeof s, "%s: buttons", what); check(s, usb.buttons, buttons);
    snprintf(s, sizeof s, "%s: players", what); check(s, pads(), n);
}

int main(void) {
    // Xbox 360 wireless: one pad, switched off with Guide held.
    setup(ROUTING_MODE_MERGE);
    xbox_mount(1, WIRELESS);
    xinput_task(); expect("360 receiver, no pad", 0, 0);
    xbox_on(1, 0); xbox_pad(1, 0, 0x04, 200); xinput_task();
    expect("360 guide held", GUIDE, 1);
    check("360 trigger held", usb.analog[ANALOG_L2], 200);
    xbox_off(1, 0); xinput_task();
    expect("360 pad off", 0, 0);
    check("360 trigger released", usb.analog[ANALOG_L2], 0);
    xbox_on(1, 0); xbox_pad(1, 0, 0x10, 0); xinput_task();
    expect("360 pad back on", A, 1);
    // Second pad on the same receiver keeps its buttons.
    xbox_on(1, 1); xbox_pad(1, 1, 0x20, 0); xinput_task();
    expect("360 two pads", A | B, 2);
    xbox_off(1, 0); xinput_task();
    expect("360 first of two off", B, 1);
    // Unplugging the receiver must leave no pointer behind.
    xbox_unmount(1); remove_players_by_address(1, -1); xinput_task();
    check("360 receiver unplugged: players", pads(), 0);

    // A wired pad is never treated as switched off.
    setup(ROUTING_MODE_MERGE);
    xbox_mount(2, WIRED);
    xinput_task(); check("wired: nothing removed", pads(), 0);

    // GameCube adapter, as HID instance 0 and behind another HID device.
    for (int inst = 0; inst < 2; inst++) {
        setup(ROUTING_MODE_MERGE);
        uint8_t dev = 3 + inst;
        gc_report(dev, inst, 1, 1); expect("gc one pad", B, 1);
        gc_report(dev, inst, 0, 0); expect("gc only pad pulled", 0, 0);
        gc_report(dev, inst, 3, 1); gc_report(dev, inst, 3, 3);
        expect("gc two pads", B, 2);
        gc_report(dev, inst, 3, 1);
        gc_report(dev, inst, 2, 0); expect("gc first of two pulled", 0, 1);
    }

    // SF30 2.4G: simple routing, one player.
    setup(ROUTING_MODE_SIMPLE);
    rf_button_b(); expect("2.4G held", A, 1);
    rf_link_lost(); expect("2.4G link lost", 0, 0);
    return done("receiver_disconnect");
}
