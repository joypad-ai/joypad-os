// The real GameCube adapter driver, with a fake USB endpoint that records which
// motors are on and can be held busy.
#include "usb/usbh/hid/devices/vendors/nintendo/gamecube_adapter.c"

static int passed, failed;
static void check(const char* what, int got, int want) {
    if (got == want) { passed++; return; }
    failed++; printf("FAIL %s: got 0x%x, want 0x%x\n", what, got, want);
}

#define DEV 4
static bool busy;
static int motors[DEV], sent;
bool tuh_hid_send_report(uint8_t d, uint8_t i, uint8_t id, const void* r, uint16_t n) {
    const uint8_t* b = r; (void)i;
    if (busy || id != 0x11 || n != 4) return false;
    motors[d] = b[0] | b[1] << 1 | b[2] << 2 | b[3] << 3;
    sent++;
    return true;
}

Player_t players[MAX_PLAYERS];
int playersCount;
static feedback_state_t fb[MAX_PLAYERS];
static uint32_t ms = 1000;
static bool present[DEV];
feedback_state_t* feedback_get_state(uint8_t p) { return &fb[p]; }
uint32_t platform_time_ms(void) { return ms; }
bool diff_than_n(uint16_t x, uint16_t y, uint8_t n) { return (x > y ? x - y : y - x) > n; }
int find_player_index(int d, int i) {
    for (int p = 0; p < MAX_PLAYERS; p++) if (players[p].dev_addr == d && players[p].instance == i) return p;
    return -1;
}
void remove_players_by_address(int d, int i) {
    for (int p = 0; p < MAX_PLAYERS; p++)
        if (players[p].dev_addr == d && (i == -1 || players[p].instance == i)) players[p].dev_addr = -1;
}
void router_device_disconnected(uint8_t d, int8_t i) { (void)d; (void)i; }
// First press joins the next free slot, as the router does.
void router_submit_input(const input_event_t* e) {
    if (find_player_index(e->dev_addr, e->instance) >= 0) return;
    for (int p = 0; p < MAX_PLAYERS; p++)
        if (players[p].dev_addr == -1) { players[p].dev_addr = e->dev_addr; players[p].instance = e->instance; return; }
}

// What hid_task() hands a driver: the feedback of the player on HID instance 0.
static void ticks(int n) {
    while (n--) {
        ms += 20;
        for (int d = 1; d < DEV; d++) if (present[d]) {
            int p = find_player_index(d, 0);
            device_output_config_t c = { .player_index = p };
            if (p >= 0) {
                c.rumble_left = fb[p].rumble.left; c.rumble_right = fb[p].rumble.right;
                c.rumble = c.rumble_left > c.rumble_right ? c.rumble_left : c.rumble_right;
            }
            gamecube_adapter_interface.task(d, 0, &c);
        }
    }
}
static void report(int d, int ports) {          // which ports have a pad, each pressing A
    gamecube_adapter_report_t r = { .report_id = 0x21 };
    for (int i = 0; i < 4; i++) if (ports & 1 << i) { r.port[i].connected = 1; r.port[i].a = 1; }
    gamecube_adapter_interface.process(d, 0, (uint8_t*)&r, sizeof r);
}
static void plug(int d) { present[d] = true; motors[d] = 0; }
static void unplug(int d) {
    report(d, 0);
    if (HID_C_UNMOUNTS && gamecube_adapter_interface.unmount) gamecube_adapter_interface.unmount(d, 0);
    remove_players_by_address(d, -1); present[d] = false;
}
static void setup(void) {
    busy = false; memset(fb, 0, sizeof fb); ticks(3);
    for (int d = 1; d < DEV; d++) if (present[d]) unplug(d);
    for (int p = 0; p < MAX_PLAYERS; p++) players[p].dev_addr = -1;
    plug(1);
}

int main(void) {
    for (int p = 0; p < MAX_PLAYERS; p++) players[p].dev_addr = -1;
    // One pad, in each port.
    for (int i = 0; i < 4; i++) {
        setup(); report(1, 1 << i); ticks(2); check("one pad: still", motors[1], 0);
        fb[0].rumble.left = 200; ticks(2); check("one pad: heavy rumble", motors[1], 1 << i);
        fb[0].rumble.left = 0; ticks(2); check("one pad: stops", motors[1], 0);
        fb[0].rumble.right = 1; ticks(2); check("one pad: light rumble", motors[1], 1 << i);
    }
    // Four pads: every combination of players rumbling.
    setup(); report(1, 0xf);
    for (int m = 0; m < 16; m++) {
        for (int p = 0; p < 4; p++) fb[p].rumble.left = m & 1 << p ? 90 : 0;
        ticks(2); check("four pads", motors[1], m);
    }
    sent = 0; ticks(20); check("nothing resent while unchanged", sent, 0);
    // Pads that joined in another order.
    setup(); report(1, 4); report(1, 5); fb[0].rumble.left = 90; ticks(2);
    check("port 3 is player 1", motors[1], 4);
    // A pad is pulled out while rumbling, then put back.
    setup(); report(1, 3); fb[0].rumble.left = 90; ticks(2); report(1, 2); ticks(2);
    check("pulled out: motor off", motors[1], 0);
    report(1, 3); ticks(2); check("put back: motor on", motors[1], 1);
    // The adapter is replugged while the game rumbles.
    setup(); report(1, 1); fb[0].rumble.left = 90; ticks(2); unplug(1); plug(1); report(1, 1); ticks(2);
    check("adapter replugged", motors[1], 1);
    // The endpoint is busy for a while.
    busy = true; fb[0].rumble.left = 0; ticks(3); check("busy: not sent yet", motors[1], 1);
    busy = false; ticks(2); check("busy, then free: stops", motors[1], 0);
    // Two adapters.
    setup(); plug(2); report(1, 1); report(2, 1);
    fb[1].rumble.left = 90; ticks(3); check("two adapters: first still", motors[1], 0); check("two adapters: second rumbles", motors[2], 1);
    fb[0].rumble.left = 90; fb[1].rumble.left = 0; ticks(3);
    check("two adapters: first rumbles", motors[1], 1); check("two adapters: second stops", motors[2], 0);

    printf("gamecube_adapter: %d/%d passed\n", passed, passed + failed);
    return failed != 0;
}
