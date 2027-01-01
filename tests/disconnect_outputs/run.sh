#!/bin/sh
# Host test: a controller disconnect releases its input on every routed output.
# SRC picks another tree's src/ to test.
set -e
cd "$(dirname "$0")"
SRC=${SRC:-../../src}
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
${CC:-cc} -std=gnu11 -w -Werror=implicit-function-declaration -DDISABLE_USB_HOST \
    '-D__not_in_flash_func(f)=f' -Istubs -I"$SRC" -I"$SRC/core/router" \
    -I"$SRC/core/services/players" -I"$SRC/core/services/profiles" \
    test_disconnect_outputs.c stubs/stubs.c "$SRC/core/router/router.c" \
    "$SRC/core/services/players/manager.c" "$SRC/core/services/profiles/profile.c" \
    "$SRC/core/services/profiles/runtime_profile.c" -o "$OUT/t"
"$OUT/t" > "$OUT/log" && rc=0 || rc=$?
grep -v '^\[' "$OUT/log"
exit $rc
