#!/bin/sh
# Host test: what the Dreamcast and 3DO outputs send after a controller disconnects.
# SRC picks another tree's src/ to test.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT

# The console drivers are mostly PIO/DMA setup. Cut out the report code, verbatim.
cut_to() { # file, start regex, end regex (exclusive), output
    awk -v s="$2" -v e="$3" '!f && $0 ~ s {f=1} f && $0 ~ e {ok=1; exit} f {print} END {exit !ok}' \
        "$1" > "$4" || { echo "cannot find '$2' .. '$3' in $1"; exit 2; }
}
DC="$SRC/native/device/dreamcast/dreamcast_device.c"
TDO="$SRC/native/device/3do/3do_device.c"
cut_to "$DC" '^static uint16_t map_buttons_to_dc' '^// CORE 1: RX ONLY' "$OUT/dc_report.inc"
cut_to "$TDO" '^static void report_done.*[{]$' '^// PIO interrupt handler' "$OUT/tdo_done.inc"
cut_to "$TDO" '^_3do_joypad_report new_3do' '^// Mode Management' "$OUT/tdo_new.inc"
cut_to "$TDO" '^void update_3do_joypad' '^// Initialization' "$OUT/tdo_store.inc"
cut_to "$TDO" '^static inline void map_usbr_to_3do_joypad' '^// Task Processing' "$OUT/tdo_map.inc"
cut_to "$TDO" '^void __not_in_flash_func.update_3do_report' '^// Input flow' "$OUT/tdo_report.inc"

build() {
    ${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -DDISABLE_USB_HOST \
        '-D__not_in_flash_func(f)=f' -Istubs -I"$OUT" -I"$SRC" -I"$SRC/core/router" \
        -I"$SRC/core/services/players" -I"$SRC/core/services/profiles" -I"$SRC/native/device/3do" \
        "$@" stubs/stubs.c "$SRC/core/router/router.c" "$SRC/core/services/players/manager.c" \
        "$SRC/core/services/profiles/profile.c" "$SRC/core/services/profiles/runtime_profile.c"
}
build test_dreamcast.c -o "$OUT/dc" & p1=$!
build test_3do.c "$SRC/native/device/3do/3do_keyboard.c" -o "$OUT/tdo" & p2=$!
wait $p1; wait $p2
rc=0
"$OUT/dc" || rc=1
"$OUT/tdo" || rc=1
exit $rc
