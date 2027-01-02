// access_bt.c - PlayStation Access controller over Bluetooth
//
// Needs its own driver because the generic one puts the face buttons in the
// wrong places, and bthid.c hands any pad on the generic driver to the DualSense
// driver when it sends report 0x31.

#include "access_bt.h"
#include "usb/usbh/hid/devices/vendors/sony/sony_access.h"
#include "core/router/router.h"
#include "core/services/players/manager.h"
#include <stdio.h>
#include <string.h>

#define ACCESS_REPORT_SHORT 0x01
#define ACCESS_REPORT_FULL  0x31

typedef struct {
    input_event_t event;  // Must be first: bthid.c reads the battery through it
    bool initialized;
} access_bt_data_t;

static access_bt_data_t access_data[BTHID_MAX_DEVICES];

static bool access_match(const char* device_name, const uint8_t* class_of_device,
                         uint16_t vendor_id, uint16_t product_id, bool is_ble)
{
    (void)class_of_device;

    if (sony_access_is_device(vendor_id, product_id)) return true;

    // By name only until the VID/PID is known. Exact, as the name is a common one.
    return !is_ble && product_id == 0 && device_name &&
           strcmp(device_name, "Access Controller") == 0;
}

static bool access_init(bthid_device_t* device)
{
    for (int i = 0; i < BTHID_MAX_DEVICES; i++) {
        if (access_data[i].initialized) continue;

        init_input_event(&access_data[i].event);
        access_data[i].initialized = true;
        access_data[i].event.type = INPUT_TYPE_GAMEPAD;
        access_data[i].event.transport = INPUT_TRANSPORT_BT_CLASSIC;
        access_data[i].event.dev_addr = device->conn_index;
        access_data[i].event.instance = 0;
        access_data[i].event.button_count = 10;
        device->driver_data = &access_data[i];
        printf("[ACCESS_BT] Init for device: %s\n", device->name);
        return true;
    }
    return false;
}

static void access_process_report(bthid_device_t* device, const uint8_t* data, uint16_t len)
{
    access_bt_data_t* access = (access_bt_data_t*)device->driver_data;
    if (!access || len < 2) return;

    bool ok = false;
    if (data[0] == ACCESS_REPORT_FULL) {
        ok = sony_access_decode(&access->event, data + 2, len - 2);
    } else if (data[0] == ACCESS_REPORT_SHORT) {
        ok = sony_access_decode_short(&access->event, data + 1, len - 1);
    }
    if (ok) router_submit_input(&access->event);
}

static void access_disconnect(bthid_device_t* device)
{
    access_bt_data_t* access = (access_bt_data_t*)device->driver_data;
    if (!access) return;

    // Release held inputs first, then free the player slot.
    router_device_disconnected(access->event.dev_addr, access->event.instance);
    remove_players_by_address(access->event.dev_addr, access->event.instance);
    init_input_event(&access->event);
    access->initialized = false;
}

const bthid_driver_t access_bt_driver = {
    .name = "PlayStation Access",
    .match = access_match,
    .init = access_init,
    .process_report = access_process_report,
    .disconnect = access_disconnect,
};

void access_bt_register(void)
{
    bthid_register_driver(&access_bt_driver);
}
