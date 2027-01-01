#!/bin/sh
# Host test: a pad lost by a receiver or adapter that stays plugged in is released.
# SRC picks another tree's src/ to test. Needs the tinyusb and tusb_xinput submodules.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
LIB=${LIB:-$SRC/lib}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -DCONFIG_USB2USB \
    '-D__not_in_flash_func(f)=f' -Istubs -I"$SRC" -I"$LIB/.." -I"$SRC/core/router" \
    -I"$SRC/core/services/players" -I"$SRC/core/services/profiles" -I"$SRC/usb/usbh/xinput" \
    -I"$LIB/tinyusb/src" -I"$LIB/tusb_xinput" \
    test_receiver_disconnect.c drv_*.c stubs/stubs.c "$SRC/core/router/router.c" \
    "$SRC/core/services/players/manager.c" "$SRC/core/services/profiles/profile.c" \
    "$SRC/core/services/profiles/runtime_profile.c" \
    "$SRC/native/host/rf24g/nrf24l01.c" -o "$OUT/t"
"$OUT/t" > "$OUT/log" && rc=0 || rc=$?
grep '^FAIL\|passed$' "$OUT/log" || tail -5 "$OUT/log"
exit $rc
