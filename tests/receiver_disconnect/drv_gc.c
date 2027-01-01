// The real GameCube adapter driver. mask: bit per port with a pad in it.
#include "usb/usbh/hid/devices/vendors/nintendo/gamecube_adapter.c"
bool diff_than_n(uint16_t x, uint16_t y, uint8_t n) { return (x > y ? x - y : y - x) > n; }
void gc_report(uint8_t dev, uint8_t instance, uint8_t mask, uint8_t a_mask) {
    gamecube_adapter_report_t r = { .report_id = 0x21 };
    for (int i = 0; i < 4; i++) {
        if (!(mask & (1 << i))) continue;
        r.port[i].connected = 1; r.port[i].a = (a_mask >> i) & 1;
        r.port[i].x1 = r.port[i].y1 = r.port[i].x2 = r.port[i].y2 = 128;
    }
    input_gamecube_adapter(dev, instance, (const uint8_t*)&r, sizeof r);
}
bool tuh_hid_send_report(uint8_t d, uint8_t i, uint8_t id, const void* r, uint16_t n) { (void)d; (void)i; (void)id; (void)r; (void)n; return true; }
