// Host test: the PlayStation Access controller over USB and Bluetooth.
//
// Runs the real registries, bthid.c, and the generic and Sony drivers. The
// reports are built from the published layout (see sony_access.h), and the
// descriptors from its field list. No whole report has been captured.
#include "bt/bthid/bthid.h"
#include "bt/bthid/bthid_registry.h"
#include "bt/transport/bt_transport.h"
#include "core/buttons.h"
#include "core/input_event.h"
#include "core/services/players/feedback.h"
#include "usb/usbh/hid/hid_registry.h"
#include <stdio.h>
#include <string.h>

static int checks, fails;
#define CHECK(ok, ...) do { checks++; if (!(ok)) { fails++; printf("FAIL " __VA_ARGS__); printf("\n"); } } while (0)

// ---- what the drivers call ----
static input_event_t ev;
static int submitted, released, freed, sent;
void router_submit_input(const input_event_t* e) { ev = *e; submitted++; }
void router_device_disconnected(uint8_t a, int8_t i) { (void)a; (void)i; released++; }
void remove_players_by_address(int a, int i) { (void)a; (void)i; freed++; }
int find_player_index(int a, int i) { (void)a; (void)i; return 0; }
static feedback_state_t fb;
feedback_state_t* feedback_get_state(uint8_t p) { (void)p; return &fb; }
void feedback_clear_dirty(uint8_t p) { (void)p; fb.rumble_dirty = fb.led_dirty = false; }
const uint8_t PLAYER_LEDS[11] = {0, 1, 2, 4, 8, 9, 10, 12, 13, 14, 15};
static uint32_t now;
uint32_t platform_time_ms(void) { return now; }
void flash_on_bt_disconnect(void) {}
static bt_connection_t conn;
static const bt_connection_t* get_connection(uint8_t c) { return c == 0 ? &conn : NULL; }
static bool send_report(uint8_t c, const uint8_t* d, uint16_t n) { (void)c; (void)d; (void)n; sent++; return true; }
static const bt_transport_t transport = {
    .get_connection = get_connection, .send_control = send_report, .send_interrupt = send_report };
const bt_transport_t* bt_transport = &transport;
void ensureAllNonZero(uint8_t* a, uint8_t* b, uint8_t* c, uint8_t* d)
{ if (!*a) *a = 1; if (!*b) *b = 1; if (!*c) *c = 1; if (!*d) *d = 1; }

// ---- reports ----
static const struct { const char* name; uint8_t byte, mask; uint32_t jp; } BTN[] = {
    {"Square", 0, 0x10, JP_BUTTON_B3}, {"Cross", 0, 0x20, JP_BUTTON_B1},
    {"Circle", 0, 0x40, JP_BUTTON_B2}, {"Triangle", 0, 0x80, JP_BUTTON_B4},
    {"L1", 1, 0x01, JP_BUTTON_L1}, {"R1", 1, 0x02, JP_BUTTON_R1},
    {"L2", 1, 0x04, JP_BUTTON_L2}, {"R2", 1, 0x08, JP_BUTTON_R2},
    {"Create", 1, 0x10, JP_BUTTON_S1}, {"Options", 1, 0x20, JP_BUTTON_S2},
    {"L3", 1, 0x40, JP_BUTTON_L3}, {"R3", 1, 0x80, JP_BUTTON_R3},
    {"PS", 2, 0x01, JP_BUTTON_A1}, {"Touchpad", 2, 0x02, JP_BUTTON_A2},
};
static const uint32_t HAT[9] = {
    JP_BUTTON_DU, JP_BUTTON_DU | JP_BUTTON_DR, JP_BUTTON_DR, JP_BUTTON_DR | JP_BUTTON_DD,
    JP_BUTTON_DD, JP_BUTTON_DD | JP_BUTTON_DL, JP_BUTTON_DL, JP_BUTTON_DL | JP_BUTTON_DU, 0 };

enum { USB, BT_FULL, BT_SHORT };
static const char* KIND[] = {"USB", "Bluetooth full", "Bluetooth short"};
typedef struct { uint8_t stick[4], l2, r2, b[3], battery, raw; } pad_t;
static const pad_t REST = {{0x80, 0x80, 0x80, 0x80}, 0, 0, {0x08, 0, 0}, 0x12, 0};
static dev_type_t usb_type;

static void send(int kind, const pad_t* p)
{
    static uint8_t count;
    uint8_t r[80] = {0};
    count++;
    if (kind == BT_SHORT) {
        uint8_t s[] = {0xA1, 0x01, p->stick[0], p->stick[1], p->stick[2], p->stick[3],
                       p->b[0], p->b[1], (uint8_t)((p->b[2] & 3) | (count << 2)), p->l2, p->r2};
        bt_on_hid_report(0, s, sizeof s);
        return;
    }
    uint8_t* body = kind == USB ? r + 1 : r + 3;
    memcpy(body, p->stick, 4);
    body[4] = p->l2; body[5] = p->r2; body[6] = count;
    memcpy(body + 7, p->b, 3);
    body[11] = count;                                  // firmware timestamp
    body[15] = p->raw;                                 // raw buttons
    for (int i = 17; i < 27; i++) body[i] = 0x80;      // raw stick, ports E1-E4
    body[27] = body[31] = 0x80;
    body[36] = p->battery;
    body[39] = 1;                                      // profile
    if (kind == USB) {
        r[0] = 0x01;
        if (usb_type != CONTROLLER_UNKNOWN) device_interfaces[usb_type]->process(1, 0, r, 64);
    } else {
        r[0] = 0xA1; r[1] = 0x31; r[2] = count << 4;
        bt_on_hid_report(0, r, 79);
    }
}

static void tasks(void) { for (int i = 0; i < 50; i++) { now += 20; bthid_task(); } }

static void check_pad(int kind, const char* when)
{
    pad_t p = REST;
    send(kind, &p); tasks(); send(kind, &p);
    // Start from a held button, so drivers that only report changes report this.
    p.b[1] = 0x01; send(kind, &p); p = REST; submitted = 0; send(kind, &p);
    CHECK(submitted == 1, "%s%s: resting report not passed on", KIND[kind], when);
    CHECK(ev.buttons == 0, "%s%s: buttons %x at rest", KIND[kind], when, ev.buttons);
    CHECK(!ev.has_motion, "%s%s: motion from a pad with no gyro", KIND[kind], when);
    CHECK(!ev.has_touch && !ev.touch[0].active && !ev.touch[1].active,
          "%s%s: touch from a pad with no touchpad", KIND[kind], when);

    for (unsigned i = 0; i < sizeof BTN / sizeof *BTN; i++) {
        p = REST; p.b[BTN[i].byte] |= BTN[i].mask; p.raw = 1u << (i % 8);
        send(kind, &p);
        CHECK(ev.buttons == BTN[i].jp, "%s%s: %s gives %x, not %x", KIND[kind], when,
              BTN[i].name, ev.buttons, BTN[i].jp);
    }
    for (int h = 0; h < 9; h++) {
        p = REST; p.b[0] = h; send(kind, &p);
        CHECK(ev.buttons == HAT[h], "%s%s: D-pad %d gives %x", KIND[kind], when, h, ev.buttons);
    }
    for (int a = 0; a < 6; a++) {
        p = REST;
        uint8_t* v = a < 4 ? &p.stick[a] : a == 4 ? &p.l2 : &p.r2;
        *v = 0xFF; p.b[1] = 0x01;  // with L1, as the generic USB driver skips some axis-only changes
        send(kind, &p);
        for (int k = 0; k < 6; k++) {
            uint8_t want = k == a ? 0xFF : k < 4 ? 0x80 : 0;
            CHECK(ev.analog[k] == want || (k > 3 && want == 0 && ev.analog[k] <= 1),
                  "%s%s: axis %d full, axis %d reads %d", KIND[kind], when, a, k, ev.analog[k]);
        }
        p = REST; send(kind, &p);
    }
}

static void check_battery(int kind)
{
    static const struct { uint8_t raw, level; bool charging; } B[] = {
        {0x12, 25, true}, {0x05, 55, false}, {0x0A, 100, false}, {0x2A, 100, false}, {0xF3, 0, false} };
    for (unsigned i = 0; i < sizeof B / sizeof *B; i++) {
        pad_t p = REST; p.battery = B[i].raw; p.b[1] = 1 + i;
        send(kind, &p);
        CHECK(ev.battery_level == B[i].level && ev.battery_charging == B[i].charging,
              "%s: battery %02x reads %d%%%s", KIND[kind], B[i].raw, ev.battery_level,
              ev.battery_charging ? " charging" : "");
    }
}

// ---- descriptors, from the published field list ----
#define AXES(...) 0x05, 0x01, __VA_ARGS__, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x75, 0x08
#define HAT_ITEM 0x05, 0x01, 0x09, 0x39, 0x15, 0x00, 0x25, 0x07, 0x75, 0x04, 0x95, 0x01, 0x81, 0x42
#define VENDOR(bits, n) 0x06, 0x00, 0xFF, 0x09, 0x20, 0x75, bits, 0x95, n, 0x81, 0x02
#define BUTTONS(n) 0x05, 0x09, 0x19, 0x01, 0x29, n, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, n, 0x81, 0x02
static const uint8_t USB_DESC[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,
    AXES(0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35, 0x09, 0x33, 0x09, 0x34), 0x95, 0x06, 0x81, 0x02,
    VENDOR(8, 1), HAT_ITEM, BUTTONS(15), 0xC0 };
static const uint8_t BT_DESC[] = {
    0x05, 0x01, 0x09, 0x05, 0xA1, 0x01, 0x85, 0x01,
    AXES(0x09, 0x30, 0x09, 0x31, 0x09, 0x32, 0x09, 0x35), 0x95, 0x04, 0x81, 0x02,
    HAT_ITEM, BUTTONS(14), VENDOR(6, 1),
    AXES(0x09, 0x33, 0x09, 0x34), 0x95, 0x02, 0x81, 0x02, 0xC0 };

static dev_type_t usb_pick(uint16_t vid, uint16_t pid)  // get_dev_type() in hid.c
{
    for (int i = 0; i < CONTROLLER_TYPE_COUNT - 2; i++)
        if (device_interfaces[i] && device_interfaces[i]->is_device &&
            device_interfaces[i]->is_device(vid, pid)) return i;
    return device_interfaces[CONTROLLER_DINPUT]->check_descriptor(1, 0, USB_DESC, sizeof USB_DESC)
        ? CONTROLLER_DINPUT : CONTROLLER_UNKNOWN;
}

static void bt_connect(const char* name, uint16_t vid, uint16_t pid)
{
    memset(&conn, 0, sizeof conn);
    strcpy(conn.name, name);
    conn.class_of_device[0] = 0x08; conn.class_of_device[1] = 0x25;
    conn.vendor_id = vid; conn.product_id = pid;
    bthid_set_hid_descriptor(0, BT_DESC, sizeof BT_DESC);
    bt_on_hid_ready(0);
}
static const char* bt_driver(void)
{
    bthid_device_t* d = bthid_get_device(0);
    return d && d->driver ? ((const bthid_driver_t*)d->driver)->name : "none";
}

int main(void)
{
    register_devices();
    usb_type = usb_pick(0x054C, 0x0E5F);
    check_pad(USB, "");
    check_battery(USB);
    if (usb_type != CONTROLLER_UNKNOWN) {  // cut-off and foreign reports
        uint8_t r[64] = {0x01};
        submitted = 0;
        if (usb_type != CONTROLLER_DINPUT) {
            for (int n = 0; n < 38; n++) device_interfaces[usb_type]->process(1, 0, r, n);
            r[0] = 0x02; device_interfaces[usb_type]->process(1, 0, r, 64);
        }
        CHECK(submitted == 0, "USB: %d short or foreign reports passed on", submitted);
    }
    CHECK(usb_pick(0x054C, 0x0CE6) == CONTROLLER_DUALSENSE, "USB: DualSense no longer on its own driver");

    bthid_registry_init();
    static const struct { const char* when; const char* name; uint16_t vid, pid; } HOW[] = {
        {", ID known", "Access Controller", 0x054C, 0x0E5F},
        {", name only", "Access Controller", 0, 0},
        {", ID after", "", 0, 0} };
    for (int h = 0; h < 3; h++) {
        bt_connect(HOW[h].name, HOW[h].vid, HOW[h].pid);
        if (h == 2) {  // the first full report beats the name and ID
            send(BT_FULL, &REST);
            bthid_update_device_info(0, "Access Controller", 0x054C, 0x0E5F);
        }
        sent = 0;
        check_pad(BT_SHORT, HOW[h].when);
        check_pad(BT_FULL, HOW[h].when);
        check_battery(BT_FULL);
        check_pad(BT_SHORT, HOW[h].when);
        CHECK(sent == 0, "Bluetooth%s: %d DualSense output reports sent", HOW[h].when, sent);
        released = freed = 0;
        bt_on_disconnect(0);
        CHECK(released == 1 && freed == 1, "Bluetooth%s: not released on disconnect", HOW[h].when);
    }
    for (int i = 0; i < 20; i++) {  // slots are given back
        bt_connect("Access Controller", 0x054C, 0x0E5F);
        submitted = 0; send(BT_FULL, &REST);
        CHECK(submitted == 1, "Bluetooth: no input after reconnect %d", i);
        bt_on_disconnect(0);
    }

    // Other pads keep their drivers
    static const struct { const char* name; uint16_t vid, pid; const char* want; } OTHER[] = {
        {"DualSense Wireless Controller", 0x054C, 0x0CE6, "Sony DualSense"},
        {"DualSense Edge Wireless Controller", 0x054C, 0x0DF2, "Sony DualSense"},
        {"Wireless Controller", 0x054C, 0x09CC, "Sony DualShock 4"},
        {"Xbox Adaptive Controller", 0x045E, 0x0B0C, "Generic BT Gamepad"},
        {"Access Controller", 0x1234, 0x5678, "Generic BT Gamepad"} };
    for (unsigned i = 0; i < sizeof OTHER / sizeof *OTHER; i++) {
        bt_connect(OTHER[i].name, OTHER[i].vid, OTHER[i].pid);
        CHECK(!strcmp(bt_driver(), OTHER[i].want), "%s (%04x:%04x) is on %s", OTHER[i].name,
              OTHER[i].vid, OTHER[i].pid, bt_driver());
        bt_on_disconnect(0);
    }

    printf("%d of %d checks passed\n", checks - fails, checks);
    return fails != 0;
}
