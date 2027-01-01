// Host stand-in for tusb.h: the real TinyUSB common, HID and host headers, logging off.
#pragma once
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include "common/tusb_common.h"
#include "class/hid/hid.h"
#include "host/usbh.h"
#include "class/hid/hid_host.h"
#undef TU_LOG1
#define TU_LOG1(...) ((void)0)
