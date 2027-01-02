// Two fake Switch 2 pads behind a fake GATT client. The pads answer the init
// commands, send input once it is turned on, and remember their light and rumble.
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "core/services/players/feedback.h"

static int passed, failed;
static const char* where = "";
static void check(const char* what, int got, int want) {
    if (got == want) { passed++; return; }
    failed++; printf("FAIL %s: %s: got %d, want %d\n", where, what, got, want);
}

#define UNUSED(x) (void)(x)
#define HCI_EVENT_PACKET 4
#define GATT_EVENT_NOTIFICATION 0xA7
#define GATT_EVENT_QUERY_COMPLETE 0xA0
#define ATT_ERROR_SUCCESS 0
#define ERROR_CODE_SUCCESS 0
#define HCI_CON_HANDLE_INVALID 0xffff
#define MAX_BLE_CONNECTIONS 2
#define BLE_CONN_INDEX_OFFSET 4
typedef uint16_t hci_con_handle_t;
typedef uint8_t bd_addr_t[6];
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

typedef struct { hci_con_handle_t handle; uint8_t conn_index; bool hid_ready; char name[8]; uint16_t vid, pid; } ble_connection_t;
static struct { ble_connection_t connections[MAX_BLE_CONNECTIONS]; } hid_state;
static ble_connection_t* find_connection_by_handle(hci_con_handle_t h) {
    for (int i = 0; i < MAX_BLE_CONNECTIONS; i++) if (hid_state.connections[i].handle == h) return &hid_state.connections[i];
    return NULL;
}

// The pads. Slot 0 is player 1 and slot 1 is player 2.
typedef struct { bool input_on, acks_on, client; int light, motor, deaf, commands, button; } pad_t;
static pad_t pads[2];
static int pad_of(hci_con_handle_t h) { for (int i = 0; i < 2; i++) if (hid_state.connections[i].handle == h) return i; return -1; }

static struct { hci_con_handle_t con; uint16_t vh, len; const uint8_t* v; } ev;
uint8_t hci_event_packet_get_type(const uint8_t* p) { return p[0]; }
hci_con_handle_t gatt_event_notification_get_handle(const uint8_t* p) { return ev.con; }
uint16_t gatt_event_notification_get_value_handle(const uint8_t* p) { return ev.vh; }
uint16_t gatt_event_notification_get_value_length(const uint8_t* p) { return ev.len; }
const uint8_t* gatt_event_notification_get_value(const uint8_t* p) { return ev.v; }
hci_con_handle_t gatt_event_query_complete_get_handle(const uint8_t* p) { return ev.con; }
uint8_t gatt_event_query_complete_get_att_status(const uint8_t* p) { return 0; }
static void notify(hci_con_handle_t h, uint16_t vh, const uint8_t* v, uint16_t n) {
    uint8_t p[2] = { GATT_EVENT_NOTIFICATION };
    ev.con = h; ev.vh = vh; ev.v = v; ev.len = n;
    for (gatt_client_notification_t* it = listeners, *next; it; it = next) {
        next = it->next;
        if (it->con_handle == h && it->attribute_handle == vh) it->callback(HCI_EVENT_PACKET, 0, p, 2);
    }
}

// What the pads still have to answer, in order
static struct { btstack_packet_handler_t done; hci_con_handle_t con; uint8_t cmd, sub; } todo[64];
static unsigned head, tail;
static int clients;     // how many connections BTstack can talk to at once
static bool has_client(int p) {
    if (p < 0) return false;
    if (!pads[p].client && pads[0].client + pads[1].client >= clients) return false;
    return pads[p].client = true;
}
uint8_t gatt_client_write_value_of_characteristic(btstack_packet_handler_t cb, hci_con_handle_t h, uint16_t vh, uint16_t n, uint8_t* v) {
    int p = pad_of(h);
    if (!has_client(p)) return 0x07;
    if (vh == 0x000B) pads[p].input_on = v[0];
    if (vh == 0x001B) pads[p].acks_on = v[0];
    todo[tail % 64].done = cb; todo[tail++ % 64].con = h;
    return 0;
}
uint8_t gatt_client_write_value_of_characteristic_without_response(hci_con_handle_t h, uint16_t vh, uint16_t n, uint8_t* v) {
    int p = pad_of(h);
    if (!has_client(p)) return 0x07;
    if (vh == 0x0012) pads[p].motor = v[2];
    if (vh != 0x0014) return 0;
    pads[p].commands++;
    if (pads[p].deaf > 0) { pads[p].deaf--; return 0; }
    if (v[0] == 0x09) pads[p].light = v[8];
    if (pads[p].acks_on) {
        todo[tail % 64].done = NULL; todo[tail % 64].con = h;
        todo[tail % 64].cmd = v[0]; todo[tail++ % 64].sub = v[3];
    }
    return 0;
}
static void answer(int most) {
    while (most-- && head != tail) {
        unsigned i = head++ % 64;
        uint8_t p[2] = { GATT_EVENT_QUERY_COMPLETE }, v[40] = { todo[i].cmd, 0, 0, todo[i].sub };
        if (pad_of(todo[i].con) < 0) continue;
        if (todo[i].done) { ev.con = todo[i].con; todo[i].done(HCI_EVENT_PACKET, 0, p, 2); }
        else notify(todo[i].con, 0x001A, v, sizeof v);
    }
}

static uint32_t ble_reports_seen, scan_timeout_end;
static int ready[2];
static feedback_state_t fb[4];
static void btstack_host_stop_scan(void) {}
static void bt_on_hid_ready(uint8_t i) { ready[i - BLE_CONN_INDEX_OFFSET]++; }
static void bthid_update_device_info(uint8_t i, const char* n, uint16_t v, uint16_t p) {}
static void gap_local_bd_addr(bd_addr_t a) { memset(a, 1, 6); }
static void bt_on_hid_report(uint8_t i, const uint8_t* d, uint16_t n) { pads[i - BLE_CONN_INDEX_OFFSET].button = d[1 + 8]; }
int find_player_index(int dev, int inst) { return dev - BLE_CONN_INDEX_OFFSET; }
feedback_state_t* feedback_get_state(uint8_t p) { return &fb[p]; }
void feedback_clear_dirty(uint8_t p) { fb[p].rumble_dirty = fb[p].led_dirty = false; }

#include "sw2.inc"

static hci_con_handle_t handle[2];
static void passes(int n) { while (n--) { answer(4); main_loop(); } }
static void join(int p) {
    pads[p] = (pad_t){ 0 }; ready[p] = 0;
    hid_state.connections[p] = (ble_connection_t){ .handle = handle[p], .vid = 0x057E, .pid = 0x2069 };
    register_switch2_hid_listener(handle[p]);
}
static void leave(int p) {
    hid_state.connections[p].handle = HCI_CON_HANDLE_INVALID;
    pads[p].client = false;
    ble_left(handle[p]);
}
static void press(int p, int b) { uint8_t v[63] = {0}; v[8] = b; if (pads[p].input_on) notify(handle[p], 0x000A, v, sizeof v); }
static void rumble(int p, int v) { fb[p].rumble.left = fb[p].rumble.right = v; fb[p].rumble_dirty = true; }
static void works(const char* when, int p, int other) {
    char s[80];
#define CHECK(what, got, want) snprintf(s, sizeof s, "%s: pad %d %s", when, p + 1, what), check(s, got, want)
    CHECK("is ready", ready[p], 1);
    CHECK("light", pads[p].light, p ? 3 : 1);
    press(p, 1 + p); passes(1); CHECK("press", pads[p].button, 1 + p);
    press(p, 0); passes(1); CHECK("release", pads[p].button, 0);
    rumble(p, 200); passes(2); CHECK("rumbles", pads[p].motor != 0, 1);
    if (other) CHECK("leaves the other still", pads[!p].motor, 0);
    rumble(p, 0); passes(2); CHECK("stops", pads[p].motor, 0);
}
static void setup(void) { leave(0); leave(1); head = tail = 0; memset(fb, 0, sizeof fb); passes(1); }

int main(void) {
    static const struct { const char* name; hci_con_handle_t a, b; int clients; } chips[] = {
        { "Pico W", 0x40, 0x41, PICO_CLIENTS }, { "nRF", 0, 1, NRF_CLIENTS }, { "ESP32", 1, 2, ESP32_CLIENTS },
    };
    hid_state.connections[0].handle = hid_state.connections[1].handle = HCI_CON_HANDLE_INVALID;
    for (int c = 0; c < 3; c++) {
        where = chips[c].name; clients = chips[c].clients; handle[0] = chips[c].a; handle[1] = chips[c].b;

        setup(); join(0); passes(20); works("one pad", 0, 0);
        setup(); join(0); passes(20); join(1); passes(20);
        works("second joins", 0, 1); works("second joins", 1, 1);
        for (int gap = 0; gap < 8; gap++) {     // the second joins while the first is still being set up
            setup(); join(0); answer(gap); join(1); passes(20);
            works("both joining", 0, 1); works("both joining", 1, 1);
        }
        for (int p = 0; p < 2; p++) {           // either one leaves, then comes back
            setup(); join(0); passes(20); join(1); passes(20);
            leave(p); passes(5); works("the other left", !p, 0);
            pads[p].commands = 0; passes(130); check("a pad that left is sent nothing", pads[p].commands, 0);
            join(p); passes(20); works("came back", 0, 1); works("came back", 1, 1);
        }
        for (int p = 0; p < 2; p++) {           // one misses a setup command and has to be asked again
            setup(); join(0); join(1); pads[p].deaf = 1; passes(20);
            pads[!p].commands = 0; passes(130);
            check("asking one again leaves the other alone", pads[!p].commands, 0);
            works("one asked again", p, 1); works("one asked again", !p, 1);
        }
    }
    printf("switch2_two_pads: %d/%d passed\n", passed, passed + failed);
    return failed != 0;
}
