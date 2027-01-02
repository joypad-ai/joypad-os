#!/bin/sh
# Host test: when two Bluetooth LE pads connect close together, the device
# information (VID/PID) of both is read, and neither read breaks the other.
# The host code is cut out of btstack_host.c, which can't be built on a host. The
# device information client is BTstack's own, so the pico-sdk submodule is needed.
# SRC picks another tree's src/ to test, BTSTACK another BTstack.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
BTSTACK=${BTSTACK:-../../src/lib/pico-sdk/lib/btstack}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
H=$SRC/bt/btstack/btstack_host.c
func() { awk -v f="$1" '!p&&index($0,f)==1&&!/;$/{p=1} p; p&&/^}/{exit}' "$H"; }
{
    grep '^static void read_.*device_information(.*);\|^static hci_con_handle_t dis_reading' "$H" || true
    grep '^#define BLE_IDENTIFY_STALL_MS' "$H"
    grep '^static void dis_client_handler(.*);' "$H"
    func 'static ble_connection_t* find_connection_by_handle('
    func 'static void read_next_device_information('
    func 'static void read_device_information('
    func 'static void dis_client_handler('
    func 'static void ble_identify_stall_task('
    echo 'static void reports_are_on(ble_connection_t *nconn) {'
    awk '/hci_con_handle_t nhandle = nconn/{p=1} /Recognize the MouthPad by the live/{exit} p' "$H"
    echo '}'
} > "$OUT/host.inc"
grep -q dis_reading "$OUT/host.inc" && Q=-DHAS_QUEUE || Q=
echo '#define ENABLE_BLE
#define ENABLE_LE_CENTRAL
#define HCI_ACL_PAYLOAD_SIZE 255
void client_missing(void);
#define btstack_assert(c) do { if (!(c)) client_missing(); } while (0)' > "$OUT/btstack_config.h"
${CC:-cc} -std=gnu11 -w $Q -Werror=implicit-function-declaration -I"$OUT" -I"$BTSTACK/src" \
    test_ble_device_info.c "$BTSTACK/src/ble/gatt-service/device_information_service_client.c" -o "$OUT/t"
"$OUT/t" > "$OUT/log" && rc=0 || rc=$?
grep '^FAIL\|passed$' "$OUT/log" || tail -5 "$OUT/log"
exit $rc
