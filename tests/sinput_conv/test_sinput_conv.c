// Host-side unit test for the SInput button/trigger conversions.
//
// Guards the protocol mapping fixed for SDL3/Steam compatibility:
// - Face buttons: byte-0 bit0=A (SOUTH), bit1=B (EAST), bit2=X (WEST),
//   bit3=Y (NORTH). SDL's SInput driver packs byte-0 usage-mask bits
//   positionally onto SDL_GAMEPAD_BUTTON indices, and its enum is
//   SOUTH=0, EAST=1, WEST=2, NORTH=3 (SDL_gamepad.h).
// - Triggers: signed 16-bit, -32768 (rest) .. 32767 (full pull). SDL reads
//   them with EXTRACTSINT16; an unsigned 0..32767 mapping puts rest at
//   mid-range (Steam shows ~50% pull at rest).
// - Decode side (sinput_host.c, sinput_ble.c) must agree with encode.
//
// The mask/layout assertions use the real sinput_descriptors.h and
// core/buttons.h. The conversion formulas mirror the firmware files, which
// pull in the full USB/BT stack and cannot be linked host-side:
//   - enc_trigger:  sinput_mode.c convert_trigger_to_s16()
//   - dec_trigger:  sinput_host.c / sinput_ble.c trigger decode
//   - enc_axis:     sinput_mode.c convert_axis_to_s16()
//   - map_face/unmap_face: sinput_mode.c convert_buttons() face section /
//     sinput_host.c + sinput_ble.c reverse-map
// If a formula changes in the firmware, update the mirror here.
//
// Build (from repo root):
//   cc -std=c11 -Wall -Isrc tests/sinput_conv/test_sinput_conv.c \
//      -o /tmp/test_sinput_conv && /tmp/test_sinput_conv
// Pass criterion: prints "ALL PASS".

#include <stdio.h>
#include <stdint.h>

// sinput_descriptors.h uses __attribute__((packed)) (GCC/Clang extension,
// native on the firmware toolchain and the documented cc build). MSVC cannot
// parse it, so neutralize it there and pair with /Zp1 (1-byte struct packing)
// so sinput_report_t still sizes to 64 bytes. The attribute is irrelevant to
// the mask/layout constants under test.
#if defined(_MSC_VER)
#define __attribute__(x)
#endif

// Masks only — skip the tusb.h-dependent USB device descriptor.
#define SINPUT_DESCRIPTORS_NO_USB
#include "usb/usbd/descriptors/sinput_descriptors.h"
#include "core/buttons.h"

static int failures;

#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: "); printf(__VA_ARGS__); printf("\n"); failures++; } } while (0)

// --- mirrors of the firmware conversions (see header comment) --------------

// sinput_mode.c convert_trigger_to_s16(): 8-bit (0-255) -> signed 16-bit.
static int16_t enc_trigger(uint8_t v)
{
    return (int16_t)((int32_t)v * 257 - 32768);
}

// sinput_host.c / sinput_ble.c trigger decode: signed 16-bit -> 8-bit (0-255).
static uint8_t dec_trigger(int16_t v)
{
    return (uint8_t)(((int32_t)v + 32768) * 255 / 65535);
}

// sinput_mode.c convert_axis_to_s16(): 8-bit centered (128) -> signed 16-bit.
static int16_t enc_axis(uint8_t v)
{
    return (int16_t)(((int32_t)v - 128) * 256);
}

// sinput_mode.c convert_buttons() face section: JP buttons -> SInput masks.
static uint32_t map_face(uint32_t buttons)
{
    uint32_t m = 0;
    if (buttons & JP_BUTTON_B1) m |= SINPUT_MASK_SOUTH;   // Cross/A
    if (buttons & JP_BUTTON_B2) m |= SINPUT_MASK_EAST;    // Circle/B
    if (buttons & JP_BUTTON_B3) m |= SINPUT_MASK_WEST;    // Square/X
    if (buttons & JP_BUTTON_B4) m |= SINPUT_MASK_NORTH;   // Triangle/Y
    return m;
}

// sinput_host.c / sinput_ble.c reverse-map: SInput masks -> JP buttons.
static uint32_t unmap_face(uint32_t sb)
{
    uint32_t b = 0;
    if (sb & SINPUT_MASK_SOUTH) b |= JP_BUTTON_B1;
    if (sb & SINPUT_MASK_EAST)  b |= JP_BUTTON_B2;
    if (sb & SINPUT_MASK_WEST)  b |= JP_BUTTON_B3;
    if (sb & SINPUT_MASK_NORTH) b |= JP_BUTTON_B4;
    return b;
}

// --- tests -----------------------------------------------------------------

// Byte-0 face bit order. SDL packs these positionally onto SOUTH..NORTH,
// so a swap here mislabels every SInput controller in Steam/SDL.
static void test_face_mask_order(void)
{
    CHECK(SINPUT_MASK_SOUTH == (1U << 0), "SOUTH must be byte-0 bit 0 (A)");
    CHECK(SINPUT_MASK_EAST  == (1U << 1), "EAST must be byte-0 bit 1 (B)");
    CHECK(SINPUT_MASK_WEST  == (1U << 2), "WEST must be byte-0 bit 2 (X)");
    CHECK(SINPUT_MASK_NORTH == (1U << 3), "NORTH must be byte-0 bit 3 (Y)");
}

static void test_face_mapping(void)
{
    CHECK(map_face(JP_BUTTON_B1) == SINPUT_MASK_SOUTH, "A must map to SOUTH (bit 0)");
    CHECK(map_face(JP_BUTTON_B2) == SINPUT_MASK_EAST,  "B must map to EAST (bit 1)");
    CHECK(map_face(JP_BUTTON_B3) == SINPUT_MASK_WEST,  "X must map to WEST (bit 2)");
    CHECK(map_face(JP_BUTTON_B4) == SINPUT_MASK_NORTH, "Y must map to NORTH (bit 3)");
    CHECK(map_face(JP_BUTTON_B1 | JP_BUTTON_B4) ==
          (SINPUT_MASK_SOUTH | SINPUT_MASK_NORTH), "A+Y must set bits 0 and 3 only");
}

// Encode/decode symmetry for the face buttons (host + BLE decode paths).
static void test_face_unmap(void)
{
    CHECK(unmap_face(SINPUT_MASK_SOUTH) == JP_BUTTON_B1, "SOUTH decodes to A");
    CHECK(unmap_face(SINPUT_MASK_EAST)  == JP_BUTTON_B2, "EAST decodes to B");
    CHECK(unmap_face(SINPUT_MASK_WEST)  == JP_BUTTON_B3, "WEST decodes to X");
    CHECK(unmap_face(SINPUT_MASK_NORTH) == JP_BUTTON_B4, "NORTH decodes to Y");
    CHECK(unmap_face(map_face(JP_BUTTON_B1 | JP_BUTTON_B2 | JP_BUTTON_B3 | JP_BUTTON_B4))
          == (JP_BUTTON_B1 | JP_BUTTON_B2 | JP_BUTTON_B3 | JP_BUTTON_B4),
          "all four face buttons round-trip");
}

// Trigger encode endpoints: rest must be -32768 (0%), full pull 32767.
static void test_trigger_encode(void)
{
    CHECK(enc_trigger(0) == -32768, "trigger rest must encode to -32768");
    CHECK(enc_trigger(255) == 32767, "full trigger pull must encode to 32767");
    int prev = enc_trigger(0);
    for (int v = 1; v <= 255; v++) {
        int cur = enc_trigger((uint8_t)v);
        CHECK(cur > prev, "trigger encode must be strictly increasing at %d", v);
        prev = cur;
    }
}

// Trigger decode endpoints (both decode sites use this formula).
static void test_trigger_decode(void)
{
    CHECK(dec_trigger(-32768) == 0,   "rest must decode to 0");
    CHECK(dec_trigger(32767) == 255,  "full pull must decode to 255");
}

// Full round-trip over all 256 input values. Exact because 257 * 255 == 65535
// (the decode divisor): dec_trigger(enc_trigger(x)) == x for every x.
static void test_trigger_roundtrip(void)
{
    for (int x = 0; x <= 255; x++) {
        int got = dec_trigger(enc_trigger((uint8_t)x));
        CHECK(got == x, "round-trip failed at %d: got %d", x, got);
    }
}

// Stick axes: 8-bit centered at 128 -> signed 16-bit centered at 0.
static void test_axis_encode(void)
{
    CHECK(enc_axis(0) == -32768, "axis low must encode to -32768");
    CHECK(enc_axis(128) == 0,    "axis center must encode to 0");
    CHECK(enc_axis(255) == 32512, "axis high must encode to 32512");
}

int main(void)
{
    test_face_mask_order();
    test_face_mapping();
    test_face_unmap();
    test_trigger_encode();
    test_trigger_decode();
    test_trigger_roundtrip();
    test_axis_encode();

    if (failures) {
        printf("%d FAILURES\n", failures);
        return 1;
    }
    printf("ALL PASS\n");
    return 0;
}