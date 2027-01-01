#!/bin/sh
# Host test: each pad on a GameCube USB adapter rumbles for its own player.
# Runs the real driver. SRC picks another tree's src/ to test.
# Needs the tinyusb submodule.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
LIB=${LIB:-$SRC/lib}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
# hid.c only calls .unmount for the drivers it lists.
U=$(awk '/^void tuh_hid_umount_cb/{p=1} p&&/->unmount\(/{exit} p&&/case CONTROLLER_GAMECUBE:/{print 1}' "$SRC/usb/usbh/hid/hid.c")
${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -DCONFIG_USB2USB -DHID_C_UNMOUNTS=${U:-0} \
    '-D__not_in_flash_func(f)=f' -Istubs -I"$SRC" -I"$LIB/tinyusb/src" \
    -I"$SRC/usb/usbh/hid/devices/vendors/nintendo" test_gamecube_adapter.c -o "$OUT/t"
"$OUT/t" > "$OUT/log" && rc=0 || rc=$?
grep '^FAIL\|passed$' "$OUT/log" || tail -5 "$OUT/log"
exit $rc
