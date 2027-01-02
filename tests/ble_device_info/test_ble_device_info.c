// Two pads on the generic Bluetooth LE HID path. BTstack's real device information
// client runs on a fake link, where each pad answers one request at a time.
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <setjmp.h>
#include "btstack_config.h"
#include "btstack_event.h"
#include "bluetooth_gatt.h"
#include "ble/gatt_client.h"
#include "ble/gatt-service/device_information_service_client.h"

static char scene[96];
static int passed, failed;
static void check(const char* what, int got, int want) {
    if (got == want) { passed++; return; }
    failed++; printf("FAIL %s: %s: got %d, want %d\n", scene, what, got, want);
}
static jmp_buf scene_end;
void client_missing(void) { check("BTstack lost the client of a read", 1, 0); longjmp(scene_end, 1); }

#define printf(...) ((void)0)  // the host code logs a lot
#define MAX_BLE_CONNECTIONS 2
#define BLE_CONN_INDEX_OFFSET 4
#define BT_BLE_VALVE 3
typedef struct { int ble; } bt_device_profile_t;
static const bt_device_profile_t BT_PROFILE_STEAM_CONTROLLER2 = { BT_BLE_VALVE };
typedef struct {
    hci_con_handle_t handle; uint8_t conn_index; char name[48]; const bt_device_profile_t* profile;
    uint16_t vid, pid, hids_cid; uint32_t connect_ms; bool dis_probe_started, dis_waiting;
} ble_connection_t;
static struct { ble_connection_t connections[MAX_BLE_CONNECTIONS]; hci_con_handle_t gatt_handle; } hid_state;
static struct { hci_con_handle_t handle; char firmware[32]; } mp_nus;

static uint32_t now_ms;
static int batteries[2], told_vid[2], valve_pad;
static hci_con_handle_t base;
static int pad_of(hci_con_handle_t h) { return h - base; }
uint32_t btstack_run_loop_get_time_ms(void) { return now_ms; }
void bthid_update_device_info(uint8_t i, const char* n, uint16_t vid, uint16_t pid) { told_vid[i - BLE_CONN_INDEX_OFFSET] = vid; }
uint8_t hids_client_disconnect(uint16_t cid) { return 0; }
static void register_valve_hid_listener(hci_con_handle_t h) { valve_pad = pad_of(h); }
static void mp_nus_mark_pending(hci_con_handle_t h) { if (mp_nus.handle == HCI_CON_HANDLE_INVALID) mp_nus.handle = h; }
static void start_battery_service_client(hci_con_handle_t h);

// The link: one request at a time per pad
static struct { bool up, busy, value_sent, no_service; btstack_context_callback_registration_t* queued; btstack_packet_handler_t cb; uint16_t uuid, vid; const char* fw; } radio[2];
static int refused;
int gatt_client_is_ready(hci_con_handle_t h) { return radio[pad_of(h)].up && !radio[pad_of(h)].busy; }
// BTstack runs the callback when the link is free, at once if it already is
uint8_t gatt_client_request_to_send_gatt_query(btstack_context_callback_registration_t* r, hci_con_handle_t h) {
    int p = pad_of(h);
    if (!radio[p].up) return ERROR_CODE_UNKNOWN_CONNECTION_IDENTIFIER;
    if (radio[p].busy) radio[p].queued = r; else r->callback(r->context);
    return 0;
}
static uint8_t request(btstack_packet_handler_t cb, hci_con_handle_t h, uint16_t uuid) {
    int p = pad_of(h);
    if (!gatt_client_is_ready(h)) { refused++; return GATT_CLIENT_IN_WRONG_STATE; }
    radio[p].busy = true; radio[p].value_sent = false; radio[p].cb = cb; radio[p].uuid = uuid;
    return 0;
}
uint8_t gatt_client_discover_primary_services_by_uuid16(btstack_packet_handler_t cb, hci_con_handle_t h, uint16_t uuid) { return request(cb, h, uuid); }
uint8_t gatt_client_read_value_of_characteristics_by_uuid16(btstack_packet_handler_t cb, hci_con_handle_t h, uint16_t a, uint16_t b, uint16_t uuid) { return request(cb, h, uuid); }
void gatt_client_deserialize_service(const uint8_t* p, int o, gatt_client_service_t* s) {
    s->start_group_handle = little_endian_read_16(p, o); s->end_group_handle = little_endian_read_16(p, o + 2);
}
uint16_t little_endian_read_16(const uint8_t* b, int p) { return b[p] | b[p + 1] << 8; }
void little_endian_store_16(uint8_t* b, uint16_t p, uint16_t v) { b[p] = v; b[p + 1] = v >> 8; }
uint32_t btstack_min(uint32_t a, uint32_t b) { return a < b ? a : b; }

static void answer_done(int p, uint8_t status) {
    uint8_t e[9] = { GATT_EVENT_QUERY_COMPLETE, 7 };
    little_endian_store_16(e, 2, base + p); e[8] = status;
    radio[p].busy = false;
    if (radio[p].cb) radio[p].cb(HCI_EVENT_PACKET, 0, e, sizeof e);
    btstack_context_callback_registration_t* r = radio[p].queued;
    if (r && !radio[p].busy) { radio[p].queued = NULL; r->callback(r->context); }
}
// The pad's next answer. False if nothing was asked.
static bool answer(int p) {
    if (!radio[p].up || !radio[p].busy || !radio[p].cb) return false;
    uint8_t e[64] = { 0 };
    little_endian_store_16(e, 2, base + p);
    bool service = radio[p].uuid == ORG_BLUETOOTH_SERVICE_DEVICE_INFORMATION;
    if (radio[p].value_sent || (service && radio[p].no_service)) { answer_done(p, 0); return true; }
    radio[p].value_sent = true;
    if (service) {
        e[0] = GATT_EVENT_SERVICE_QUERY_RESULT; e[1] = 26; e[8] = 10; e[10] = 40;
        radio[p].cb(HCI_EVENT_PACKET, 0, e, 28);
        return true;
    }
    int n = 3; memcpy(e + 12, "abc", 3);
    if (radio[p].uuid == ORG_BLUETOOTH_CHARACTERISTIC_FIRMWARE_REVISION_STRING) { n = strlen(radio[p].fw); memcpy(e + 12, radio[p].fw, n); }
    if (radio[p].uuid == ORG_BLUETOOTH_CHARACTERISTIC_PNP_ID) {
        n = 7; e[12] = 2; little_endian_store_16(e, 13, radio[p].vid); little_endian_store_16(e, 15, 0x10 + p);
    }
    e[0] = GATT_EVENT_CHARACTERISTIC_VALUE_QUERY_RESULT; e[1] = 10 + n; e[10] = n;
    radio[p].cb(HCI_EVENT_PACKET, 0, e, 12 + n);
    return true;
}

#include "host.inc"

static void start_battery_service_client(hci_con_handle_t h) { if (find_connection_by_handle(h)) batteries[pad_of(h)] = 1; }

#define VID(p) (0x1110 + (p))
static void link_up(int p) {
    hid_state.connections[p] = (ble_connection_t){ .handle = base + p, .conn_index = BLE_CONN_INDEX_OFFSET + p, .connect_ms = now_ms };
    hid_state.gatt_handle = base + p;
    radio[p].up = true; radio[p].busy = false; batteries[p] = told_vid[p] = 0;
}
static void join(int p) { link_up(p); reports_are_on(&hid_state.connections[p]); }
static void leave(int p, bool host_first) {
    for (int step = 0; step < 2; step++) {
        if ((step == 0) == host_first) {
            memset(&hid_state.connections[p], 0, sizeof(ble_connection_t));
            hid_state.connections[p].handle = HCI_CON_HANDLE_INVALID;
        } else {
            // BTstack fails the request in progress first, then drops the link
            if (radio[p].busy) answer_done(p, ATT_ERROR_HCI_DISCONNECT_RECEIVED);
            radio[p].up = radio[p].busy = false; radio[p].queued = NULL;
        }
    }
}
static void answers(int p, int n) { while (n-- > 0 && answer(p)) {} }
static int seconds;
static void settle_for(int s) {
    seconds = s;
    for (int i = 0; i < s * 100; i++) { answer(i & 1); now_ms += 10; ble_identify_stall_task(); }
}
static void settle(void) { settle_for(2); }
static void is_read(const char* who, int p) {
    char what[64];
    snprintf(what, sizeof what, "%s: VID within %d s", who, seconds); check(what, told_vid[p], radio[p].vid);
    snprintf(what, sizeof what, "%s: battery started", who); check(what, batteries[p], 1);
}
static void reset(void) {
    memset(&hid_state, 0, sizeof hid_state); memset(radio, 0, sizeof radio);
    refused = 0; now_ms = 1000; valve_pad = -1;
    mp_nus.handle = HCI_CON_HANDLE_INVALID; mp_nus.firmware[0] = 0;
    for (int p = 0; p < 2; p++) {
        hid_state.connections[p].handle = HCI_CON_HANDLE_INVALID; radio[p].vid = VID(p); radio[p].fw = p ? "1.1" : "1.0";
        batteries[p] = told_vid[p] = 0;
    }
#ifdef HAS_QUEUE
    dis_reading = HCI_CON_HANDLE_INVALID;
#endif
    device_information_service_client_init();
}
#define SCENE(...) snprintf(scene, sizeof scene, __VA_ARGS__); reset(); if (!setjmp(scene_end))

#define READ_STEPS 22  // answers in one whole read
int main(void) {
    static const hci_con_handle_t bases[] = { 0, 0x40 };
    for (volatile int b = 0; b < 2; b++) {
        base = bases[b];
        SCENE("one pad") { join(0); settle(); is_read("pad", 0); }
        for (volatile int k = 0; k <= READ_STEPS; k++) for (volatile int order = 0; order < 2; order++) {
            SCENE("one pad leaves after %d answers, order %d", k, order) {
                join(0); answers(0, k); leave(0, order); settle();
                join(1); settle_for(30); is_read("next pad", 1);
            }
        }
        for (volatile int first = 0; first < 2; first++) {
            for (volatile int k = 0; k <= READ_STEPS; k++) {
                const int a = first, z = !first;
                SCENE("second joins after %d answers", k) {
                    join(a); answers(a, k); join(z); settle();
                    is_read("first", a); is_read("second", z); check("requests refused", refused, 0);
                }
                for (volatile int order = 0; order < 2; order++) {
                    SCENE("first leaves after %d answers, order %d", k, order) {
                        join(a); answers(a, k); join(z); leave(a, order); settle();
                        is_read("second", z); check("requests refused", refused, 0);
                        join(a); settle(); is_read("first, back again", a);
                    }
                }
                SCENE("second leaves while it waits, %d answers", k) {
                    join(a); answers(a, k); join(z); leave(z, true); settle();
                    is_read("first", a);
                    join(z); settle(); is_read("second, back again", z);
                }
                SCENE("second is stuck before its reports are on, %d answers", k) {
                    link_up(z); now_ms += 3495; join(a); answers(a, k); settle();
                    is_read("first", a); check("second: VID", told_vid[z], radio[z].vid);
                }
            }
            const int a = first, z = !first;
            SCENE("first has no device information") {
                radio[a].no_service = true; join(a); join(z); settle();
                check("first: battery started", batteries[a], 1); is_read("second", z);
            }
            SCENE("second is busy when its turn comes") {
                join(a); join(z); radio[z].busy = true; radio[z].cb = NULL;
                settle(); is_read("first", a);
                answer_done(z, 0); settle(); is_read("second", z); check("requests refused", refused, 0);
            }
            SCENE("the relay's firmware version") {
                radio[a].vid = 0x1915; join(a); hid_state.connections[a].pid = 0;
                mp_nus_mark_pending(base + a); join(z); settle();
                check("is the MouthPad's", strcmp(mp_nus.firmware, radio[a].fw), 0);
            }
            SCENE("second is a Steam Controller 2") {
                radio[z].vid = 0x28DE; join(a); answers(a, 5); join(z); settle();
                is_read("first", a); check("goes to its own driver", valve_pad, z);
            }
        }
    }
#undef printf
    printf("%d of %d passed\n", passed, passed + failed);
    return failed != 0;
}
