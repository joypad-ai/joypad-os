#!/bin/sh
# Host test: two Switch 2 pads connected over Bluetooth at once are both set up,
# and each keeps its own input, player light and rumble.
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
    cut_range '// Deferred processing to avoid stack overflow in BTstack callback' '// Forward declare Switch 2 functions'
    grep '^static gatt_client_[a-z]*_t \(xbox\|switch2\)_hid_' "$H"
    grep '^static void switch2_cleanup_on_disconnect(.*);' "$H"
    cut_range '// Get conn_index for BLE connection' '// ====='
    awk '/^static void route_pending_ble_reports\(void\)$/{p=1} p; p&&/^}/{exit}' "$H"
    cut_range '// Switch 2 ATT handles' 'static void start_hids_client('
    echo 'static void main_loop(void) {'
    cut_range '// Process any pending BLE HID report' '// Advance deferred post-HID setup'
    cut_range '    // Handle Switch 2 rumble/LED feedback passthrough' '// Check scan timeout'
    echo '}'
    echo 'static void ble_left(hci_con_handle_t handle) {'
    cut_range "// Unregister " '// Cancel any in-flight'
    cut_range '// Clean up Switch 2 state' '// Tear down Valve'
    echo '}'
} > "$OUT/sw2.inc"
# How many connections BTstack can talk to at once
clients() { awk '$2=="MAX_NR_GATT_CLIENTS"{print $3}' "$SRC/bt/btstack/$1"; }
${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -DPICO_CLIENTS="$(clients btstack_config.h)" \
    -DNRF_CLIENTS="$(clients btstack_config_nrf.h)" -DESP32_CLIENTS="$(clients btstack_config_esp32.h)" -I"$OUT" -I"$SRC" \
    test_switch2_two_pads.c -o "$OUT/t"
"$OUT/t" > "$OUT/log" && rc=0 || rc=$?
grep '^FAIL\|passed$' "$OUT/log" || tail -5 "$OUT/log"
exit $rc
