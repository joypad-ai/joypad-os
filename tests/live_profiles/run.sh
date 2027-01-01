#!/bin/sh
# Runs the real storage file of each platform with the real PROFILE.SELECT and
# PROFILE.DELETE handlers. SRC=<tree> tests another checkout. Exits 0 when every check holds.
cd "$(dirname "$0")" || exit 2
SRC=${SRC:-../..}; T=$(mktemp -d); rc=0
trap 'rm -rf "$T"' EXIT
for c in select delete; do
    sed -n "/^static void cmd_profile_$c(/,/^}/p" "$SRC/src/usb/usbd/cdc/cdc_commands.c" > "$T/$c.inc"
    [ -s "$T/$c.inc" ] || { echo "cmd_profile_$c not found"; exit 2; }
done
for f in src/core/services/storage/flash.c nrf/src/flash_nrf.c esp/main/flash_esp32.c wch/src/flash_wch.c; do
    echo "== $f"
    # macOS wants "segment,section" names, so drop the CH32 .noinit placement.
    sed 's/__attribute__((section(".noinit")))//' "$SRC/$f" > "$T/backend.c"
    ${CC:-cc} -std=gnu11 -Wno-format-truncation -include pico/stdlib.h -Istubs -I"$SRC/src" -I"$T" \
        -DBACKEND='"backend.c"' test_live_profiles.c -o "$T/t" && "$T/t" || rc=1
done
exit $rc
