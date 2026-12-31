#!/bin/sh
# Host test: mouse movement survives the UART link. SRC picks another tree's src/.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration \
    '-D__not_in_flash_func(f)=f' -Istubs -I"$SRC" \
    test_uart_mouse.c "$SRC/native/device/uart/uart_device.c" \
    "$SRC/native/host/uart/uart_host.c" -o "$OUT/t"
"$OUT/t" > "$OUT/log" && rc=0 || rc=$?
grep -v '^\[' "$OUT/log"
exit $rc
