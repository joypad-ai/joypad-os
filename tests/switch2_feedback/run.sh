#!/bin/sh
# Host test: a Switch 2 pad over Bluetooth gets its player light and rumble after
# it reconnects, keeps them when another pad leaves, and no failed write is lost.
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
    grep '^#define SW2_' "$H"
    cut_range '// Init state machine states' '} sw2_init_state_t;'; echo '} sw2_init_state_t;'
    grep '^static gatt_client_notification_t xbox_hid_notification_listener' "$H"
    # One listener on older trees, one per connection since
    if grep -q 'xbox_hid_notification_listener\[' "$H"; then echo '#define XBOX xbox_hid_notification_listener[1]'
    else echo '#define XBOX xbox_hid_notification_listener'; fi
    grep '^static void switch2_cleanup_on_disconnect(.*);' "$H"
    echo 'static void ble_left(hci_con_handle_t handle) {'
    cut_range "// Unregister " '// Cancel any in-flight'
    cut_range '// Clean up Switch 2 state' '// Tear down Valve'
    echo '}'
    cut_range '// Switch 2 init state machine' '// Forward declare'
    cut_range '// Rumble state tracking' '// Register Switch 2 notification listener'
    echo 'static void connected(ble_connection_t* conn, hci_con_handle_t con_handle) {'
    cut_range '    sw2_init_handle = con_handle;' '    printf("[SW2_BLE] Connection:'
    echo '}'
} > "$OUT/sw2.inc"
${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -I"$OUT" -I"$SRC" \
    test_switch2_feedback.c -o "$OUT/t"
"$OUT/t" > "$OUT/log" && rc=0 || rc=$?
grep '^FAIL\|passed$' "$OUT/log" || tail -5 "$OUT/log"
exit $rc
