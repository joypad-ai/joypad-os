// Just enough of TinyUSB for the USB drivers' headers to compile on a host.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define TU_ATTR_PACKED __attribute__((packed))
#define TU_LOG1(...) ((void)0)
#define TU_LOG2(...) ((void)0)
#define CFG_TUH_HID 8
#define MAX_DEVICES 8
enum { HID_USAGE_PAGE_DESKTOP = 1, HID_USAGE_PAGE_SIMULATE = 2, HID_USAGE_PAGE_BUTTON = 9 };
enum {
    HID_USAGE_DESKTOP_MOUSE = 0x02, HID_USAGE_DESKTOP_KEYBOARD = 0x06,
    HID_USAGE_DESKTOP_X = 0x30, HID_USAGE_DESKTOP_Y, HID_USAGE_DESKTOP_Z,
    HID_USAGE_DESKTOP_RX, HID_USAGE_DESKTOP_RY, HID_USAGE_DESKTOP_RZ,
    HID_USAGE_DESKTOP_WHEEL = 0x38, HID_USAGE_DESKTOP_HAT_SWITCH = 0x39,
};
