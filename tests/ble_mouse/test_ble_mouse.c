// Host test: the BLE mouse output must pass on every count of movement.
// Runs the real ble_output.c with a fake router in front and a fake BLE link
// behind it that sends one report each time the test grants a slot.
//
// Run from this directory with the pico-sdk btstack submodule checked out:
//   ./run.sh
// Prints "ALL PASS" and exits 0 when every check holds.

#include <stdio.h>
static int quiet(const char *fmt, ...) { (void)fmt; return 0; }
#define printf quiet     // the firmware's own logging
#include "bt/ble_output/ble_output.c"
#undef printf

static input_event_t queued;
static bool has_event;
const input_event_t *router_get_output(output_target_t o, uint8_t p)
{
    (void)o; (void)p;
    if (!has_event) return NULL;
    has_event = false;
    return &queued;
}
flash_t *flash_get_settings(void) { return NULL; }

static bool requested;
uint8_t hids_device_request_can_send_now_event(hci_con_handle_t h)
{
    (void)h;
    requested = true;
    return 0;
}

static long got_x, got_y, got_wheel;
static int mouse_reports, key_reports;
static uint8_t host_buttons, host_key;
uint8_t hids_device_send_input_report_for_id(hci_con_handle_t h, uint16_t id,
                                             const uint8_t *r, uint16_t len)
{
    (void)h; (void)len;
    if (id == 1) { host_key = r[2]; key_reports++; }
    if (id == 2) {
        host_buttons = r[0];
        got_x += (int8_t)r[1]; got_y += (int8_t)r[2]; got_wheel += (int8_t)r[3];
        mouse_reports++;
    }
    return 0;
}

// One BLE send opportunity.
static void slot(void)
{
    if (!requested) return;
    requested = false;
    uint8_t ev[] = { HCI_EVENT_HIDS_META, 3, HIDS_SUBEVENT_CAN_SEND_NOW, 1, 0 };
    packet_handler(HCI_EVENT_PACKET, 0, ev, sizeof(ev));
}
static void drain(void) { for (int i = 0; i < 1000 && requested; i++) slot(); }

static void connect(ble_output_mode_t mode)
{
    ble_output_init();
    current_mode = mode;
    pending_type = PENDING_NONE;
    con_handle = 1;
    ble_connected = true;
    requested = false;
    got_x = got_y = got_wheel = 0;
    mouse_reports = key_reports = 0;
    host_buttons = host_key = 0;
}

static void mouse(int dx, int dy, int wheel, uint32_t buttons)
{
    init_input_event(&queued);
    queued.type = INPUT_TYPE_MOUSE;
    queued.delta_x = dx; queued.delta_y = dy; queued.delta_wheel = wheel;
    queued.buttons = buttons;
    has_event = true;
    ble_output_task();
}
static void key(uint8_t code)
{
    init_input_event(&queued);
    queued.type = INPUT_TYPE_KEYBOARD;
    queued.kb_keys[0] = code;
    has_event = true;
    ble_output_task();
}

static int checks, failed;
static void check(const char *what, int arg, long got, long want)
{
    checks++;
    if (got == want) return;
    if (++failed <= 12) printf("FAIL %s (%d): got %ld want %ld\n", what, arg, got, want);
}

int main(void)
{
    // Steady movement: every report is the same, and every one counts.
    for (int d = -127; d <= 127; d++) {
        connect(BLE_MODE_MOUSE);
        for (int i = 0; i < 50; i++) { mouse(d, -d, 0, 0); slot(); }
        drain();
        check("steady x", d, got_x, 50L * d);
        check("steady y", d, got_y, -50L * d);
    }
    // A mouse faster than the link: several events per send slot.
    for (int per = 2; per <= 16; per++) {
        connect(BLE_MODE_KBM);
        long wx = 0, wy = 0, ww = 0;
        for (int i = 0; i < 400; i++) {
            int dx = (i * 37) % 61 - 25, dy = 30 - (i * 53) % 71, w = i % 9 == 0;
            wx += dx; wy += dy; ww += w;
            mouse(dx, dy, w, 0);
            if (i % per == 0) slot();
        }
        drain();
        check("several per slot x", per, got_x, wx);
        check("several per slot y", per, got_y, wy);
        check("several per slot wheel", per, got_wheel, ww);
    }
    // High-resolution pointers send more than one report can carry.
    int big[] = { 128, 200, 255, 256, 2047, -128, -129, -300, -2047 };
    for (unsigned i = 0; i < sizeof(big) / sizeof(big[0]); i++) {
        connect(BLE_MODE_MOUSE);
        mouse(big[i], -big[i], 0, 0);
        drain();
        check("large x", big[i], got_x, big[i]);
        check("large y", big[i], got_y, -big[i]);
    }
    // Buttons, and no traffic when nothing changed.
    connect(BLE_MODE_MOUSE);
    mouse(0, 0, 0, JP_BUTTON_B1); drain();
    check("press", 0, host_buttons, 1);
    for (int i = 0; i < 5; i++) { mouse(0, 0, 0, JP_BUTTON_B1); drain(); }
    check("held button is sent once", 0, mouse_reports, 1);
    mouse(3, 0, 0, 0); mouse(4, 0, 0, 0); drain();
    check("release", 0, host_buttons, 0);
    check("movement with release", 0, got_x, 7);
    int before = mouse_reports;
    mouse(0, 0, 0, 0); drain();
    check("idle sends nothing", 0, mouse_reports, before);
    // Keyboard and mouse share one send slot: neither may erase the other.
    connect(BLE_MODE_KBM);
    key(4); drain();
    check("key down", 0, host_key, 4);
    key(0); mouse(5, 6, 0, JP_BUTTON_B1); drain();
    check("key release before mouse", 0, host_key, 0);
    check("mouse after key release", 0, got_x, 5);
    mouse(5, 0, 0, 0); key(4); drain();
    check("mouse before key", 0, got_x, 10);
    check("button release before key", 0, host_buttons, 0);
    check("key after mouse", 0, host_key, 4);
    // Movement queued when the link drops must not appear on the next one.
    connect(BLE_MODE_MOUSE);
    mouse(100, 0, 0, JP_BUTTON_B1);
    uint8_t gone[] = { HCI_EVENT_DISCONNECTION_COMPLETE, 4, 0, 1, 0, 0x08 };
    packet_handler(HCI_EVENT_PACKET, 0, gone, sizeof(gone));
    con_handle = 1; ble_connected = true; requested = false;
    mouse(2, 0, 0, 0); drain();
    check("reconnect", 0, got_x, 2);

    if (failed) printf("%d of %d FAILED\n", failed, checks);
    else printf("ALL PASS (%d checks)\n", checks);
    return failed != 0;
}
