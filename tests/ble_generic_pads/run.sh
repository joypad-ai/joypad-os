#!/bin/sh
# Host test: two pads on the generic Bluetooth LE HID path at once both get a
# HID client, and each keeps its own battery level when the other joins or leaves.
# The code under test is cut out of btstack_host.c, which can't be built on a host.
# SRC picks another tree's src/ to test.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
H=$SRC/bt/btstack/btstack_host.c
func() { awk -v f="$1" '!p&&index($0,f)==1&&!/;$/{p=1} p; p&&/^}/{exit}' "$H"; }
{
    func 'static ble_connection_t* find_connection_by_handle('
    func 'static ble_connection_t* find_connection_by_hids_cid('
    func 'static int get_ble_conn_index_by_handle('
    func 'static void start_hids_client('
    func 'static void bas_client_handler('
    func 'static void start_battery_service_client('
    echo 'static void host_sees_disconnect(ble_connection_t *conn) {'
    awk '/uint16_t dcid = conn->hids_cid;/{p=1} /hid_state.gatt_state = GATT_IDLE;/&&p{exit} p' "$H"
    echo 'hid_state.gatt_handle = 0; }'
} > "$OUT/host.inc"
# How many clients of a kind BTstack has room for
room() { awk -v n="$2" '$2==n{print $3}' "$SRC/bt/btstack/$1"; }
rc=0
for c in "PicoW btstack_config.h 64" "nRF btstack_config_nrf.h 0" "ESP32 btstack_config_esp32.h 0"; do
    set -- $c
    ${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -DCHIP="\"$1\"" -DFIRST_HANDLE="$3" \
        -DHIDS_ROOM="$(room $2 MAX_NR_HIDS_CLIENTS)" -DBAS_ROOM="$(room $2 MAX_NR_BATTERY_SERVICE_CLIENTS)" \
        -I"$OUT" test_ble_generic_pads.c -o "$OUT/t"
    "$OUT/t" > "$OUT/log" || rc=1
    grep '^FAIL\|passed$' "$OUT/log" || { tail -5 "$OUT/log"; rc=1; }
done
exit $rc
