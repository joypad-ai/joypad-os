// The real Xbox host driver and the real app handler, with a fake USB endpoint
// that records what each pad was sent and can be held busy.
#include "lib/tusb_xinput/xinput_host.c"
#include "usb/usbh/xinput/xinput.c"

static int passed, failed;
static void check(const char* what, int got, int want) {
    if (got == want) { passed++; return; }
    failed++; printf("FAIL %s: got %d, want %d\n", what, got, want);
}

// --- USB: one transfer at a time per endpoint, as in TinyUSB ---
#define DEV 4
#define EPS 8
static bool busy[DEV][EPS], hold;       // hold: transfers never finish
static int light[DEV][EPS], motor[DEV][EPS], sent;
bool usbh_edpt_claim(uint8_t d, uint8_t e) { return (e & 0x80) || !busy[d][e]; }
bool usbh_edpt_release(uint8_t d, uint8_t e) { if (!(e & 0x80)) busy[d][e] = false; return true; }
bool usbh_edpt_busy(uint8_t d, uint8_t e) { return !(e & 0x80) && busy[d][e]; }
bool usbh_edpt_xfer_with_callback(uint8_t d, uint8_t e, uint8_t* b, uint16_t n, tuh_xfer_cb_t c, uintptr_t u) {
    (void)c; (void)u;
    if (e & 0x80) return true;
    busy[d][e] = true;
    sent++;
    if (n == 3 && b[0] == 0x01) light[d][e] = b[2] ? b[2] - 5 : 0;                                  // wired LED
    else if (n == 8 && b[0] == 0x00 && b[1] == 0x08) motor[d][e] = b[3];                            // wired rumble
    else if (b[0] == 0x00 && b[2] == 0x08 && b[3] >= 0x40) light[d][e] = b[3] > 0x40 ? b[3] - 0x45 : 0;  // wireless LED
    else if (b[0] == 0x00 && b[1] == 0x01) motor[d][e] = b[5];                                      // wireless rumble
    return true;
}
static void finish(void) { if (!hold) memset(busy, 0, sizeof busy); }
void tuh_task_ext(uint32_t t, bool i) { (void)t; (void)i; memset(busy, 0, sizeof busy); }
void usbh_driver_set_config_complete(uint8_t d, uint8_t i) { (void)d; (void)i; }
bool tuh_edpt_open(uint8_t d, tusb_desc_endpoint_t const* e) { (void)d; (void)e; return true; }
bool tuh_control_xfer(tuh_xfer_t* x) { (void)x; return true; }
bool tuh_vid_pid_get(uint8_t d, uint16_t* v, uint16_t* p) { (void)d; *v = *p = 0; return true; }
void tuh_xinput_report_sent_cb(uint8_t d, uint8_t i, uint8_t const* r, uint16_t n) { (void)d; (void)i; (void)r; (void)n; }
usbh_class_driver_t const usbh_intel_wireless_series_driver;

// --- The rest of the firmware ---
Player_t players[MAX_PLAYERS];
int playersCount;
static feedback_state_t fb[MAX_PLAYERS];
static uint32_t ms = 1000;
feedback_state_t* feedback_get_state(uint8_t p) { return &fb[p]; }
uint32_t platform_time_ms(void) { return ms; }
uint32_t platform_time_us(void) { return ms * 1000; }
void platform_sleep_ms(uint32_t t) { ms += t; }
void hid_set_product_name(uint8_t d, const char* n) { (void)d; (void)n; }
void router_submit_input(const input_event_t* e) { (void)e; }
void router_device_disconnected(uint8_t d, int8_t i) { (void)d; (void)i; }
static void seat(int slot, int dev, int inst) {
    players[slot] = (Player_t){ .dev_addr = dev, .instance = inst, .transport = INPUT_TRANSPORT_USB };
}
void remove_players_by_address(int d, int i) {
    for (int p = 0; p < MAX_PLAYERS; p++)
        if (players[p].dev_addr == d && (i == -1 || players[p].instance == i)) seat(p, -1, -1);
    playersCount = 0;
    for (int p = 0; p < MAX_PLAYERS; p++) if (players[p].dev_addr != -1) playersCount = p + 1;
}
static void join(int slot, int dev, int inst) { seat(slot, dev, inst); if (playersCount <= slot) playersCount = slot + 1; }

static void ticks(int n) { while (n--) { ms += 20; xinput_task(); finish(); } }
static void plug(uint8_t dev, int type) {
    xinputh_device_t* d = get_dev(dev);
    memset(light[dev], 0, sizeof light[dev]); memset(motor[dev], 0, sizeof motor[dev]);
    d->inst_count = type == XBOX360_WIRELESS ? 4 : 1;
    for (int i = 0; i < d->inst_count; i++) {
        xinputh_interface_t* x = &d->instances[i];
        x->type = type; x->ep_in = 0x81 + i; x->ep_out = 1 + i;
        x->epin_size = x->epout_size = 32;
        x->connected = type != XBOX360_WIRELESS;
        tuh_xinput_mount_cb(dev, i, x);
        finish();
    }
}
static void unplug(uint8_t dev) { xinputh_close(dev); remove_players_by_address(dev, -1); }
static void link(uint8_t dev, uint8_t slot, bool on) {   // receiver says a pad came or went
    uint8_t* b = get_instance(dev, slot)->epin_buf;
    memset(b, 0, 32); b[0] = 0x08; b[1] = on ? 0x80 : 0;
    xinputh_xfer_cb(dev, 0x81 + slot, XFER_RESULT_SUCCESS, 2);
    if (!on) light[dev][1 + slot] = motor[dev][1 + slot] = 0;   // it powers up dark and still
}
static void setup(void) {
    for (int d = 1; d < DEV; d++) xinputh_close(d);
    for (int p = 0; p < MAX_PLAYERS; p++) seat(p, -1, -1);
    playersCount = 0; hold = false; finish();
    memset(fb, 0, sizeof fb);
    ticks(2);
}

int main(void) {
    setup();
    plug(1, XBOX360_WIRED); join(0, 1, 0); ticks(3);
    check("wired: light", light[1][1], 1);
    sent = 0; ticks(20); check("wired: nothing resent while unchanged", sent, 0);
    fb[0].rumble.left = 200; ticks(3); check("wired: rumble", motor[1][1], 200);
    unplug(1); plug(1, XBOX360_WIRED); join(0, 1, 0); ticks(3);
    check("wired replugged: light", light[1][1], 1);
    check("wired replugged while the game rumbles", motor[1][1], 200);
    fb[0].rumble.left = 0; ticks(3); check("wired replugged: rumble stops", motor[1][1], 0);
    unplug(1); plug(2, XBOX360_WIRED); join(0, 2, 0); ticks(3);
    check("another pad in the same slot: light", light[2][1], 1);

    // Two pads; the first leaves and the second moves up a slot.
    setup();
    plug(1, XBOX360_WIRED); join(0, 1, 0); plug(2, XBOX360_WIRED); join(1, 2, 0); ticks(3);
    check("two pads: first light", light[1][1], 1); check("two pads: second light", light[2][1], 2);
    xinputh_close(1); seat(0, 2, 0); seat(1, -1, -1); playersCount = 1; ticks(3);
    check("moved up a slot: light", light[2][1], 1);

    // Wireless, with the player kept or removed when the pad turns off.
    for (int removed = 0; removed < 2; removed++) {
        setup();
        plug(1, XBOX360_WIRELESS); link(1, 0, true); join(0, 1, 0); link(1, 1, true); join(1, 1, 1); ticks(3);
        check("wireless: first light", light[1][1], 1); check("wireless: second light", light[1][2], 2);
        fb[1].rumble.left = 90; ticks(3); check("wireless: second rumbles", motor[1][2], 90);
        link(1, 1, false);
        if (removed) remove_players_by_address(1, 1);
        sent = 0; ticks(3); check("wireless off: nothing sent", sent, 0);
        link(1, 1, true); join(1, 1, 1); ticks(3);
        check("wireless back on: light", light[1][2], 2);
        check("wireless back on while the game rumbles", motor[1][2], 90);
        // The only pad on the receiver.
        link(1, 1, false); remove_players_by_address(1, 1);
        link(1, 0, false); if (removed) remove_players_by_address(1, 0);
        ticks(3); link(1, 0, true); join(0, 1, 0); ticks(3);
        check("only wireless pad back on: light", light[1][1], 1);
    }

    // Light and rumble changing together, and an endpoint that is busy for a while.
    setup();
    plug(1, XBOX360_WIRED); join(0, 1, 0); ticks(3);
    fb[0].rumble.left = 150; fb[0].led.pattern = 0x04; ticks(3);
    check("together: light", light[1][1], 3); check("together: rumble", motor[1][1], 150);
    fb[0].rumble.left = 0; fb[0].led.pattern = 0x02; ticks(3);
    check("together: light again", light[1][1], 2); check("together: rumble stops", motor[1][1], 0);
    fb[0].rumble.left = 150; ticks(3);
    busy[1][1] = hold = true; fb[0].rumble.left = 0; ticks(3);
    check("busy: not sent yet", motor[1][1], 150);
    hold = false; finish(); ticks(3);
    check("busy, then free: rumble stops", motor[1][1], 0);

    // A player that is not an Xbox pad is left alone.
    setup(); join(0, 3, 0); fb[0].rumble.left = 50; sent = 0; ticks(5);
    check("other USB pad: nothing sent", sent, 0);

    printf("xinput_feedback: %d/%d passed\n", passed, passed + failed);
    return failed != 0;
}
