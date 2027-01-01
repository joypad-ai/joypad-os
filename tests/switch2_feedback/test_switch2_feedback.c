// The Switch 2 Bluetooth light and rumble code, with a fake GATT link that
// records what the pad was sent and can refuse writes.
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "core/services/players/feedback.h"

static int passed, failed;
static void check(const char* what, int got, int want) {
    if (got == want) { passed++; return; }
    failed++; printf("FAIL %s: got %d, want %d\n", what, got, want);
}

typedef uint16_t hci_con_handle_t;
#define ERROR_CODE_SUCCESS 0
typedef struct { hci_con_handle_t con_handle; bool on; } gatt_client_notification_t;
typedef struct { int unused; } gatt_client_characteristic_t;
typedef struct { uint16_t pid; } ble_connection_t;
static gatt_client_notification_t xbox_hid_notification_listener, switch2_hid_notification_listener;
void gatt_client_stop_listening_for_characteristic_value_updates(gatt_client_notification_t* n) { n->on = false; }

static bool refuse;
static int light, motor_l, motor_r, lights_sent, rumbles_sent;
uint8_t gatt_client_write_value_of_characteristic_without_response(hci_con_handle_t h, uint16_t v, uint16_t n, uint8_t* b) {
    (void)h;
    if (refuse) return 0x57;
    if (v == 0x0014 && b[0] == 0x09) { light = b[8]; lights_sent++; }
    if (v == 0x0012) {
        rumbles_sent++;
        if (n == 21) motor_l = motor_r = b[2];
        else { motor_l = b[2]; motor_r = b[18]; }
    }
    return ERROR_CODE_SUCCESS;
}

static ble_connection_t pad = { 0x2069 };
static int player;
static feedback_state_t fb[4];
ble_connection_t* find_connection_by_handle(hci_con_handle_t h) { (void)h; return &pad; }
int get_ble_conn_index_by_handle(hci_con_handle_t h) { return h ? 1 : -1; }
int find_player_index(int d, int i) { (void)d; (void)i; return player; }
feedback_state_t* feedback_get_state(uint8_t p) { return &fb[p]; }
void feedback_clear_dirty(uint8_t p) { fb[p].rumble_dirty = fb[p].led_dirty = false; }

#include "sw2.inc"

#define PAD 0x40
#define OTHER 0x41
static void ticks(int n) { while (n--) switch2_handle_feedback(); }
static void rumble(int p, int l, int r) { fb[p].rumble.left = l; fb[p].rumble.right = r; fb[p].rumble_dirty = true; }
static void led(int p, int pattern) { fb[p].led.pattern = pattern; fb[p].led_dirty = true; }
static void join(int p) {
    connected(&pad, PAD);
    switch2_hid_notification_listener = switch2_ack_notification_listener = (gatt_client_notification_t){ PAD, true };
    light = 0x01; motor_l = motor_r = 0;    // what the init sequence leaves on the pad
    sw2_init_state = SW2_INIT_DONE;
    player = p;
}
static void setup(int p) {
    ble_left(sw2_init_handle); refuse = false; memset(fb, 0, sizeof fb); pad.pid = 0x2069; join(p); ticks(8);
}

int main(void) {
    for (int p = 0; p < 4; p++) {
        setup(p); check("light for the player number", light, (2 << p) - 1);
        setup(p); led(p, 1 << p); ticks(2); check("light set by the console", light, (2 << p) - 1);
        ble_left(PAD); join(p); ticks(2); check("light after a reconnect", light, (2 << p) - 1);
    }
    setup(1); led(1, 2); ticks(2); lights_sent = rumbles_sent = 0; ticks(30);
    check("light not resent while unchanged", lights_sent, 0);
    check("rumble not sent while still", rumbles_sent, 0);
    player = 0; ticks(2); check("moved up a slot: light", light, 1);

    for (int gc = 0; gc < 2; gc++) {
        setup(0); if (gc) pad.pid = 0x2073;
        rumble(0, 200, 0); ticks(2); check("rumble", motor_l != 0, 1);
        rumbles_sent = 0; ticks(60); check("rumble refreshed", rumbles_sent, 10);
        refuse = true; rumble(0, 0, 0); ticks(3); refuse = false; ticks(1);
        check("stop refused once: sent later", motor_l, 0);
        refuse = true; rumble(0, 200, 0); ticks(3); refuse = false; ticks(1);
        check("start refused once: sent later", motor_l != 0, 1);
        ble_left(PAD); join(0); ticks(1); check("reconnected while the game rumbles", motor_l != 0, 1);
    }
    setup(0); refuse = true; led(0, 4); ticks(3); refuse = false; ticks(1);
    check("light refused once: sent later", light, 7);

    // Another Bluetooth pad turns off.
    setup(0); xbox_hid_notification_listener = (gatt_client_notification_t){ OTHER, true };
    ble_left(OTHER);
    check("other pad left: its listener is off", xbox_hid_notification_listener.on, 0);
    check("other pad left: input still heard", switch2_hid_notification_listener.on, 1);
    check("other pad left: replies still heard", switch2_ack_notification_listener.on, 1);
    rumble(0, 200, 200); ticks(2); check("other pad left: rumble", motor_r != 0, 1);
    xbox_hid_notification_listener = (gatt_client_notification_t){ OTHER, true };
    ble_left(PAD);
    check("this pad left: Xbox input still heard", xbox_hid_notification_listener.on, 1);
    check("this pad left: its listeners are off", switch2_hid_notification_listener.on + switch2_ack_notification_listener.on, 0);
    rumbles_sent = 0; rumble(0, 90, 90); ticks(20); check("this pad left: nothing sent", rumbles_sent, 0);

    printf("switch2_feedback: %d/%d passed\n", passed, passed + failed);
    return failed != 0;
}
