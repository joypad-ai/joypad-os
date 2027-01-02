#!/bin/sh
# Host test: the PlayStation Access controller over USB and Bluetooth.
# SRC picks another tree's src/ to test.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
V=$SRC/usb/usbh/hid/devices/vendors
B=$SRC/bt/bthid
# The registries name every driver. Empty stand-ins for the ones not built here.
{
    echo '#include "usb/usbh/hid/hid_device.h"'
    sed -n 's/^ *device_interfaces\[.*= &\(.*\);/__attribute__((weak)) DeviceInterface \1;/p' "$SRC/usb/usbh/hid/hid_registry.c"
    sed -n 's/^ *\([a-z0-9_]*_register\)();.*/__attribute__((weak)) void \1(void) {}/p' "$B/bthid_registry.c"
} > "$OUT/others.c"
FILES="$SRC/usb/usbh/hid/hid_registry.c $SRC/usb/usbh/hid/devices/generic/hid_gamepad.c
    $SRC/usb/usbh/hid/devices/generic/hid_parser.c $B/bthid.c $B/bthid_registry.c
    $B/devices/generic/bthid_gamepad.c $B/devices/vendors/sony/ds3_bt.c
    $B/devices/vendors/sony/ds4_bt.c $B/devices/vendors/sony/ds5_bt.c"
for f in "$V/sony/sony_access.c" "$B/devices/vendors/sony/access_bt.c"; do
    [ ! -f "$f" ] || FILES="$FILES $f"
done
# The DualSense USB driver pulls in more of the firmware; only its ID check matters.
cat >> "$OUT/others.c" <<'C'
static bool is_ds5(uint16_t v, uint16_t p) { return v == 0x054C && p == 0x0CE6; }
DeviceInterface sony_ds5_interface = { .name = "Sony DualSense", .is_device = is_ds5 };
C
sed -i.bak '/weak.*sony_ds5_interface/d' "$OUT/others.c"
${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -DSINPUT_DESCRIPTORS_NO_USB -Istubs -I"$SRC" \
    test_ps_access.c "$OUT/others.c" $FILES -o "$OUT/t"
"$OUT/t" > "$OUT/log" || rc=1
grep '^FAIL\|passed$' "$OUT/log" || { tail -5 "$OUT/log"; rc=1; }
exit ${rc:-0}
