// The real Xbox host driver and the real app handler, fed raw receiver packets.
#include "lib/tusb_xinput/xinput_host.c"
#include "usb/usbh/xinput/xinput.c"

bool usbh_edpt_claim(uint8_t d, uint8_t e) { (void)d; (void)e; return true; }
bool usbh_edpt_release(uint8_t d, uint8_t e) { (void)d; (void)e; return true; }
bool usbh_edpt_busy(uint8_t d, uint8_t e) { (void)d; (void)e; return false; }
bool usbh_edpt_xfer_with_callback(uint8_t d, uint8_t e, uint8_t* b, uint16_t n, tuh_xfer_cb_t c, uintptr_t u) {
    (void)d; (void)e; (void)b; (void)n; (void)c; (void)u; return true;
}
void usbh_driver_set_config_complete(uint8_t d, uint8_t i) { (void)d; (void)i; }
bool tuh_edpt_open(uint8_t d, tusb_desc_endpoint_t const* e) { (void)d; (void)e; return true; }
bool tuh_control_xfer(tuh_xfer_t* x) { (void)x; return true; }
void tuh_task_ext(uint32_t t, bool i) { (void)t; (void)i; }
bool tuh_vid_pid_get(uint8_t d, uint16_t* v, uint16_t* p) { (void)d; *v = *p = 0; return true; }
void hid_set_product_name(uint8_t d, const char* n) { (void)d; (void)n; }
usbh_class_driver_t const usbh_intel_wireless_series_driver;

static void packet(uint8_t dev, uint8_t slot, const uint8_t* p, uint8_t n) {
    memset(get_instance(dev, slot)->epin_buf, 0, 32);
    memcpy(get_instance(dev, slot)->epin_buf, p, n);
    xinputh_xfer_cb(dev, 0x81 + slot, XFER_RESULT_SUCCESS, 29);
}
void xbox_mount(uint8_t dev, int type) {
    xinputh_device_t* d = get_dev(dev);
    d->inst_count = 4;
    for (int i = 0; i < 4; i++) {
        d->instances[i].type = type;
        d->instances[i].ep_in = 0x81 + i; d->instances[i].ep_out = 0x01 + i;
        d->instances[i].epin_size = d->instances[i].epout_size = 32;
        d->instances[i].connected = type != XBOX360_WIRELESS;
        tuh_xinput_mount_cb(dev, i, &d->instances[i]);
    }
}
void xbox_on(uint8_t dev, uint8_t slot)  { packet(dev, slot, (uint8_t[]){ 0x08, 0x80 }, 2); }
void xbox_off(uint8_t dev, uint8_t slot) { packet(dev, slot, (uint8_t[]){ 0x08, 0x00 }, 2); }
// buttons_hi: 0x10 = A, 0x20 = B, 0x04 = Guide
void xbox_pad(uint8_t dev, uint8_t slot, uint8_t buttons_hi, uint8_t lt) {
    packet(dev, slot, (uint8_t[]){ 0x00, 0x01, 0x00, 0xf0, 0x00, 0x13, 0x00, buttons_hi, lt }, 9);
}
void xbox_unmount(uint8_t dev) { xinputh_close(dev); }
void tuh_xinput_report_sent_cb(uint8_t d, uint8_t i, uint8_t const* r, uint16_t n) { (void)d; (void)i; (void)r; (void)n; }
