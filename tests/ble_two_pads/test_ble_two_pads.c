// The Bluetooth LE input path, from GATT notification to the HID layer, with a
// fake GATT client that keeps its listeners the way BTstack does.
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

static int passed, failed;
static void check(const char* what, int got, int want) {
    if (got == want) { passed++; return; }
    failed++; printf("FAIL %s: got %d, want %d\n", what, got, want);
}

#define UNUSED(x) (void)(x)
#define HCI_EVENT_PACKET 4
#define GATT_EVENT_NOTIFICATION 0xA7
#define HCI_CON_HANDLE_INVALID 0xffff
#define MAX_BLE_CONNECTIONS 2
#define BLE_CONN_INDEX_OFFSET 4
typedef uint16_t hci_con_handle_t;
typedef void (*btstack_packet_handler_t)(uint8_t, uint16_t, uint8_t*, uint16_t);
typedef struct { uint16_t value_handle, end_handle; } gatt_client_characteristic_t;
typedef struct gatt_client_notification {
    struct gatt_client_notification* next;
    btstack_packet_handler_t callback;
    hci_con_handle_t con_handle;
    uint16_t attribute_handle;
} gatt_client_notification_t;

// Adding a listener that is already in the list only changes its fields, as in BTstack
static gatt_client_notification_t* listeners;
void gatt_client_listen_for_characteristic_value_updates(gatt_client_notification_t* n, btstack_packet_handler_t cb,
                                                         hci_con_handle_t h, gatt_client_characteristic_t* c) {
    n->callback = cb; n->con_handle = h; n->attribute_handle = c->value_handle;
    for (gatt_client_notification_t* it = listeners; it; it = it->next) if (it == n) return;
    n->next = listeners; listeners = n;
}
void gatt_client_stop_listening_for_characteristic_value_updates(gatt_client_notification_t* n) {
    for (gatt_client_notification_t** it = &listeners; *it; it = &(*it)->next) if (*it == n) { *it = n->next; return; }
}

static struct { hci_con_handle_t con; uint16_t vh, len; const uint8_t* v; } ev;
uint8_t hci_event_packet_get_type(const uint8_t* p) { return p[0]; }
hci_con_handle_t gatt_event_notification_get_handle(const uint8_t* p) { return ev.con; }
uint16_t gatt_event_notification_get_value_handle(const uint8_t* p) { return ev.vh; }
uint16_t gatt_event_notification_get_value_length(const uint8_t* p) { return ev.len; }
const uint8_t* gatt_event_notification_get_value(const uint8_t* p) { return ev.v; }

typedef struct { hci_con_handle_t handle; uint8_t conn_index; bool hid_ready; char name[8]; } ble_connection_t;
static struct { ble_connection_t connections[MAX_BLE_CONNECTIONS]; } hid_state;
static ble_connection_t* find_connection_by_handle(hci_con_handle_t h) {
    for (int i = 0; i < MAX_BLE_CONNECTIONS; i++) if (hid_state.connections[i].handle == h) return &hid_state.connections[i];
    return NULL;
}
static uint32_t ble_reports_seen, scan_timeout_end;
static void btstack_host_stop_scan(void) {}
static void bt_on_hid_ready(uint8_t i) {}

// What the HID layer last heard from each pad: its button byte, and how long the report was
static int button[8], length[8], heard[8];
static void bt_on_hid_report(uint8_t i, const uint8_t* d, uint16_t n) { button[i] = d[1 + 8]; length[i] = n; heard[i]++; }

static gatt_client_notification_t switch2_hid_notification_listener;
static gatt_client_characteristic_t switch2_hid_characteristic;
#include "ble.inc"

#define A 0x40
#define B 0x41
static void send(hci_con_handle_t h, int down) {
    bool sw2 = switch2_hid_notification_listener.callback && switch2_hid_notification_listener.con_handle == h;
    uint8_t v[64] = {0}, p[2] = { GATT_EVENT_NOTIFICATION };
    v[8] = down; ev.con = h; ev.vh = sw2 ? SW2_INPUT_REPORT_HANDLE : 0x001E; ev.len = sw2 ? 64 : 16; ev.v = v;
    for (gatt_client_notification_t* it = listeners, *next; it; it = next) {
        next = it->next;
        if (it->con_handle == h && it->attribute_handle == ev.vh) it->callback(HCI_EVENT_PACKET, 0, p, 2);
    }
}
static void join(int slot, hci_con_handle_t h, bool sw2) {
    hid_state.connections[slot] = (ble_connection_t){ .handle = h };
    if (!sw2) { register_ble_hid_listener(h); return; }
    switch2_hid_characteristic.value_handle = SW2_INPUT_REPORT_HANDLE;
    gatt_client_listen_for_characteristic_value_updates(&switch2_hid_notification_listener,
        switch2_hid_notification_handler, h, &switch2_hid_characteristic);
}
static void leave(int slot) {
    hci_con_handle_t h = hid_state.connections[slot].handle;
    hid_state.connections[slot] = (ble_connection_t){ .handle = HCI_CON_HANDLE_INVALID };
    stop_listening(h);
}
static void setup(bool a_sw2) {
    leave(0); leave(1); main_loop();
    memset(&switch2_hid_notification_listener, 0, sizeof switch2_hid_notification_listener);
    memset(button, 0, sizeof button); memset(heard, 0, sizeof heard);
    join(0, A, a_sw2); join(1, B, false);
}

int main(void) {
    hid_state.connections[0].handle = hid_state.connections[1].handle = HCI_CON_HANDLE_INVALID;
    for (int sw2 = 0; sw2 < 2; sw2++) {
        printf("first pad: %s\n", sw2 ? "Switch 2" : "Xbox");
        setup(sw2);
        send(A, 1); main_loop(); check("first pad heard after a second joins", button[4], 1);
        check("its report length", length[4], sw2 ? 65 : 17);
        send(B, 2); main_loop(); check("second pad heard", button[5], 2);
        check("second pad leaves the first alone", button[4], 1);

        // Both report between two passes of the main loop
        setup(sw2);
        send(A, 1); send(B, 2); main_loop();
        check("both pressed at once: first", button[4], 1); check("both pressed at once: second", button[5], 2);
        send(A, 0); send(B, 3); main_loop();
        check("first lets go as second presses", button[4], 0); check("second still heard", button[5], 3);
        send(B, 0); send(A, 1); main_loop();
        check("second lets go as first presses", button[5], 0); check("first still heard", button[4], 1);
        int n = heard[4] + heard[5]; main_loop(); check("nothing is routed twice", heard[4] + heard[5], n);
        send(A, 2); send(A, 3); main_loop(); check("newest report from one pad wins", button[4], 3);

        // Either one leaves, then comes back
        setup(sw2); leave(1); send(A, 1); main_loop(); check("second left: first heard", button[4], 1);
        send(B, 1); main_loop(); check("second left: not heard", heard[5], 0);
        join(1, B, false); send(B, 1); send(A, 0); main_loop();
        check("second back: heard", button[5], 1); check("second back: first heard", button[4], 0);
        setup(sw2); leave(0); send(B, 1); main_loop(); check("first left: second heard", button[5], 1);
        join(0, A, sw2); send(A, 1); send(B, 0); main_loop();
        check("first back: heard", button[4], 1); check("first back: second heard", button[5], 0);
    }
    printf("ble_two_pads: %d/%d passed\n", passed, passed + failed);
    return failed != 0;
}
