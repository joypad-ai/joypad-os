#!/bin/sh
# Host test: Xbox pads get their player light and rumble after a replug, a
# power cycle or a slot change, and nothing is lost while the endpoint is busy.
# SRC picks another tree's src/ to test. Needs the tinyusb and tusb_xinput submodules.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
LIB=${LIB:-$SRC/lib}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -DCONFIG_USB2USB \
    '-D__not_in_flash_func(f)=f' -Istubs -I"$SRC" -I"$LIB/.." -I"$SRC/usb/usbh/xinput" \
    -I"$LIB/tinyusb/src" -I"$LIB/tusb_xinput" test_xinput_feedback.c -o "$OUT/t"
"$OUT/t" > "$OUT/log" && rc=0 || rc=$?
grep '^FAIL\|passed$' "$OUT/log" || tail -5 "$OUT/log"
exit $rc
