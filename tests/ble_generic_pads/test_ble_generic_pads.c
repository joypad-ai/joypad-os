// Two pads on the generic Bluetooth LE HID path, with fake HID and battery
// clients that come from a fixed pool and are looked up the way BTstack does it.
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>

static int passed, failed;
static void check(const char* what, int got, int want) {
    if (got == want) { passed++; return; }
    failed++; printf("FAIL %s %s: got %d, want %d\n", CHIP, what, got, want);
}

#define UNUSED(x) (void)(x)
#define HCI_CON_HANDLE_INVALID 0xffff
#define HCI_EVENT_GATTSERVICE_META 0xF0
#define GATTSERVICE_SUBEVENT_BATTERY_SERVICE_CONNECTED 1
#define GATTSERVICE_SUBEVENT_BATTERY_SERVICE_LEVEL 2
#define ERROR_CODE_SUCCESS 0
#define ERROR_CODE_COMMAND_DISALLOWED 0x0C
#define BTSTACK_MEMORY_ALLOC_FAILED 0x56
#define ATT_ERROR_SUCCESS 0
#define HID_PROTOCOL_MODE_REPORT 1
#define MAX_BLE_CONNECTIONS 2
#define BLE_CONN_INDEX_OFFSET 4
typedef uint16_t hci_con_handle_t;
typedef void (*btstack_packet_handler_t)(uint8_t, uint16_t, uint8_t*, uint16_t);
enum { BLE_STATE_DISCOVERING = 1 };
typedef struct { hci_con_handle_t handle; uint8_t conn_index; int state; uint16_t hids_cid, bas_cid; } ble_connection_t;
static struct { ble_connection_t connections[MAX_BLE_CONNECTIONS]; hci_con_handle_t gatt_handle; uint16_t bas_cid; } hid_state;
static struct { hci_con_handle_t handle; uint8_t last_battery; } mp_nus;

// One pool per kind of client
typedef struct { bool used; hci_con_handle_t con; uint16_t cid; btstack_packet_handler_t cb; } client_t;
static client_t hids[HIDS_ROOM], bas[BAS_ROOM];
static uint16_t next_cid;
static client_t* by_con(client_t* p, int n, hci_con_handle_t h) {
    for (int i = 0; i < n; i++) if (p[i].used && p[i].con == h) return &p[i];
    return NULL;
}
static uint8_t open_client(client_t* p, int n, hci_con_handle_t h, btstack_packet_handler_t cb, uint16_t* cid) {
    if (by_con(p, n, h)) return ERROR_CODE_COMMAND_DISALLOWED;
    *cid = ++next_cid;  // BTstack hands out the id before it looks for room
    for (int i = 0; i < n; i++) if (!p[i].used) { p[i] = (client_t){ true, h, *cid, cb }; return ERROR_CODE_SUCCESS; }
    return BTSTACK_MEMORY_ALLOC_FAILED;
}
static uint8_t close_client(client_t* p, int n, uint16_t cid) {
    for (int i = 0; i < n; i++) if (p[i].used && p[i].cid == cid) { p[i].used = false; return 0; }
    return 2;
}
static int in_use(client_t* p, int n) { int c = 0; while (n--) c += p[n].used; return c; }

uint8_t hids_client_connect(hci_con_handle_t h, btstack_packet_handler_t cb, int mode, uint16_t* cid) { return open_client(hids, HIDS_ROOM, h, cb, cid); }
uint8_t hids_client_disconnect(uint16_t cid) { return close_client(hids, HIDS_ROOM, cid); }
uint8_t battery_service_client_connect(hci_con_handle_t h, btstack_packet_handler_t cb, uint32_t ms, uint16_t* cid) { return open_client(bas, BAS_ROOM, h, cb, cid); }
uint8_t battery_service_client_disconnect(uint16_t cid) { return close_client(bas, BAS_ROOM, cid); }

static struct { uint8_t sub, level; uint16_t cid; } ev;
uint8_t hci_event_packet_get_type(const uint8_t* p) { return p[0]; }
uint8_t hci_event_gattservice_meta_get_subevent_code(const uint8_t* p) { return ev.sub; }
uint8_t gattservice_subevent_battery_service_connected_get_status(const uint8_t* p) { return 0; }
uint8_t gattservice_subevent_battery_service_connected_get_num_instances(const uint8_t* p) { return 1; }
uint8_t gattservice_subevent_battery_service_level_get_att_status(const uint8_t* p) { return 0; }
uint8_t gattservice_subevent_battery_service_level_get_level(const uint8_t* p) { return ev.level; }
uint16_t gattservice_subevent_battery_service_level_get_bas_cid(const uint8_t* p) { return ev.cid; }

static int battery[8];
void bthid_set_battery_level(uint8_t conn_index, uint8_t level) { battery[conn_index] = level; }
static void hids_client_handler(uint8_t t, uint16_t c, uint8_t* p, uint16_t n) {}

#include "host.inc"

static hci_con_handle_t handle_of(int pad) { return FIRST_HANDLE + pad; }
static int heard(int pad) { return battery[BLE_CONN_INDEX_OFFSET + pad]; }

static void join(int pad) {
    ble_connection_t* c = &hid_state.connections[pad];
    *c = (ble_connection_t){ .handle = handle_of(pad) };
    start_hids_client(c);
    if (!by_con(hids, HIDS_ROOM, c->handle)) return;  // no HID client, so setup stops here
    c->conn_index = BLE_CONN_INDEX_OFFSET + pad;
    start_battery_service_client(c->handle);
}
// BTstack frees the clients of a lost link itself, before or after the host code runs
static void leave(int pad, bool btstack_first) {
    for (int step = 0; step < 2; step++) {
        if ((step == 0) == btstack_first) {
            client_t* c;
            if ((c = by_con(hids, HIDS_ROOM, handle_of(pad)))) c->used = false;
            if ((c = by_con(bas, BAS_ROOM, handle_of(pad)))) c->used = false;
        } else host_sees_disconnect(&hid_state.connections[pad]);
    }
}
static void pad_sends_level(int pad, uint8_t level) {
    client_t* c = by_con(bas, BAS_ROOM, handle_of(pad));
    if (!c) return;
    uint8_t p[1] = { HCI_EVENT_GATTSERVICE_META };
    ev.sub = GATTSERVICE_SUBEVENT_BATTERY_SERVICE_LEVEL; ev.level = level; ev.cid = c->cid;
    c->cb(4, 0, p, 1);
}
static void has_input(const char* what, int pad) {
    client_t* c = by_con(hids, HIDS_ROOM, handle_of(pad));
    ble_connection_t* owner = c ? find_connection_by_hids_cid(c->cid) : NULL;
    check(what, owner ? (int)(owner - hid_state.connections) : -1, pad);
}
static void reset(void) {
    memset(&hid_state, 0, sizeof hid_state); memset(hids, 0, sizeof hids); memset(bas, 0, sizeof bas);
    memset(battery, 0, sizeof battery);
    for (int i = 0; i < MAX_BLE_CONNECTIONS; i++) hid_state.connections[i].handle = HCI_CON_HANDLE_INVALID;
    mp_nus.handle = HCI_CON_HANDLE_INVALID; mp_nus.last_battery = 0;
}

int main(void) {
    reset(); join(0);
    has_input("one pad: input", 0);
    pad_sends_level(0, 80); check("one pad: battery", heard(0), 80);

    for (int first = 0; first < 2; first++) for (int order = 0; order < 2; order++) {
        int second = !first;
        reset(); join(first); join(second);
        has_input("two pads: first has input", first);
        has_input("two pads: second has input", second);
        pad_sends_level(first, 80); pad_sends_level(second, 30);
        check("two pads: first's battery", heard(first), 80);
        check("two pads: second's battery", heard(second), 30);
        pad_sends_level(first, 79);
        check("first's battery drops: first", heard(first), 79);
        check("first's battery drops: second", heard(second), 30);

        for (int gone = 0; gone < 2; gone++) {
            int stays = !gone;
            leave(gone, order);
            has_input("one left: other has input", stays);
            check("one left: HID clients in use", in_use(hids, HIDS_ROOM), 1);
            check("one left: battery clients in use", in_use(bas, BAS_ROOM), 1);
            pad_sends_level(stays, 50); check("one left: other's battery", heard(stays), 50);
            join(gone);
            has_input("came back: input", gone);
            pad_sends_level(gone, 60); check("came back: battery", heard(gone), 60);
            check("came back: other's battery", heard(stays), 50);
        }
    }

    // The relay shows the MouthPad's battery, whichever pad connected last
    reset(); join(0); mp_nus.handle = handle_of(0); join(1);
    pad_sends_level(1, 20); pad_sends_level(0, 90);
    check("relay battery", mp_nus.last_battery, 90);

    // A pad that left while its device information was being read
    reset(); join(0); start_battery_service_client(handle_of(1));
    check("gone pad: battery clients in use", in_use(bas, BAS_ROOM), 1);

    printf("%s: %d of %d passed\n", CHIP, passed, passed + failed);
    return failed != 0;
}
