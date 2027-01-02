#!/bin/sh
# Host test: two Bluetooth LE pads connected at once both keep their input.
# The code under test is cut out of btstack_host.c, which can't be built on a host.
# SRC picks another tree's src/ to test.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
H=$SRC/bt/btstack/btstack_host.c
cut_range() { awk -v a="$1" -v b="$2" 'index($0,a){p=1} p&&index($0,b){exit} p' "$H"; }
{
    grep '^#define SW2_INPUT_REPORT_HANDLE' "$H"
    cut_range '// Deferred processing to avoid stack overflow in BTstack callback' '// Forward declare Switch 2 functions'
    grep '^static gatt_client_[a-z]*_t \(xbox\|switch2\)_hid_' "$H"
    # One listener on older trees, one per connection since
    if grep -q 'switch2_hid_notification_listener\[' "$H"; then echo '#define SW2_INPUT switch2_hid_notification_listener[0]'
    else echo '#define SW2_INPUT switch2_hid_notification_listener'; fi
    cut_range '// Get conn_index for BLE connection' '// ====='
    awk '/^static void route_pending_ble_reports\(void\)$/{p=1} p; p&&/^}/{exit}' "$H"
    echo 'static void main_loop(void) {'
    cut_range '// Process any pending BLE HID report' '// Retry Switch 2 init'
    echo '}'
    cut_range '// Handle notifications directly from gatt_client listener API' '// ====='
    awk '/^static void switch2_hid_notification_handler\(.*\)$/{p=1} p; p&&/^}/{exit}' "$H"
    echo 'static void stop_listening(hci_con_handle_t handle) {'
    cut_range '// Unregister ' '// Cancel any in-flight'
    echo '}'
} > "$OUT/ble.inc"
${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -I"$OUT" test_ble_two_pads.c -o "$OUT/t"
"$OUT/t" > "$OUT/log" && rc=0 || rc=$?
grep '^FAIL\|passed$' "$OUT/log" || tail -5 "$OUT/log"
exit $rc
