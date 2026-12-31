#!/bin/sh
# Build and run the BLE mouse host test. SRC picks another tree's src/ to test.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
SDK=${SDK:-../../src/lib/pico-sdk}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
${CC:-cc} -std=gnu11 -w -DENABLE_BLE -DCFG_TUSB_MCU=0 -Istubs \
    -I"$SRC" -I"$SRC/bt/ble_output" -I"$SRC/bt/btstack" -I"$SRC/apps/usb2ble" \
    -I"$SRC/usb/usbd" -I../../src/lib/tinyusb/src -I"$SDK/lib/btstack/src" \
    test_ble_mouse.c stubs/unused.c "$SRC/bt/ble_output/ble_output_mouse.c" \
    "$SRC/bt/ble_output/ble_output_keyboard.c" -o "$OUT/test"
"$OUT/test"
