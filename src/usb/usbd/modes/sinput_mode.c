// sinput_mode.c - SInput USB device mode
// SPDX-License-Identifier: Apache-2.0
// Copyright 2024 Robert Dale Smith
//
// SInput protocol implementation for SDL/Steam compatibility.
// Based on Handheld Legend's SInput HID specification.

#include "tusb.h"
#include <stdio.h>
#include "../usbd_mode.h"
#include "../usbd.h"
#include "descriptors/sinput_descriptors.h"
#include "core/buttons.h"
#include "core/services/players/manager.h"
#include "platform/platform.h"
#include <string.h>

#if (defined(CONFIG_USB_HOST) || defined(CONFIG_USB)) && !defined(DISABLE_USB_HOST)
#include "usb/usbh/hid/hid_registry.h"
extern int hid_get_ctrl_type(uint8_t dev_addr, uint8_t instance);
#endif

#ifdef ENABLE_BTSTACK
#include "bt/bthid/bthid.h"
#endif

// ============================================================================
// SINPUT FACE STYLES
// ============================================================================

// Face style values (byte 5, upper 3 bits) - per canonical SInput spec
// (HandHeldLegend SINPUT-LIB-HID sinput_lib_types.h: sinput_sdl_face_style_t)
// NOTE: GameCube/Nintendo/Sony order was previously wrong (NINTENDO=2, SONY=3,
// GAMECUBE=4) which caused Steam to render wrong face button labels.
#define SINPUT_FACE_UNKNOWN      0
#define SINPUT_FACE_XBOX         1  // ABXY
#define SINPUT_FACE_GAMECUBE     2  // AXBY
#define SINPUT_FACE_NINTENDO     3  // BAYX
#define SINPUT_FACE_SONY         4  // Cross/Circle/Square/Triangle

// Gamepad physical type values (byte 4) - per canonical SInput spec
// (HandHeldLegend SINPUT-LIB-HID sinput_lib_types.h: sinput_sdl_gamepad_type_t).
// SDL3 clamps to SDL_GAMEPAD_TYPE_COUNT — values >12 collapse to UNKNOWN.
// N64=12 and SNES=13 were non-canonical (12 silently meant STEAM in SDL3);
// native N64/SNES inputs now fall back to STANDARD with NINTENDO face style.
#define SINPUT_TYPE_UNKNOWN      0
#define SINPUT_TYPE_STANDARD     1
#define SINPUT_TYPE_XBOX360      2
#define SINPUT_TYPE_XBOXONE      3
#define SINPUT_TYPE_PS3          4
#define SINPUT_TYPE_PS4          5
#define SINPUT_TYPE_PS5          6
#define SINPUT_TYPE_SWITCH_PRO   7
#define SINPUT_TYPE_JOYCON_L     8
#define SINPUT_TYPE_JOYCON_R     9
#define SINPUT_TYPE_JOYCON_PAIR  10
#define SINPUT_TYPE_GAMECUBE     11
#define SINPUT_TYPE_STEAM        12

// ============================================================================
// STATE
// ============================================================================

static sinput_report_t sinput_report;
static uint8_t rumble_left = 0;
static uint8_t rumble_right = 0;
static bool rumble_dirty = false;  // Only send feedback when changed
static uint8_t player_led = 0;
static bool player_led_dirty = false;
static uint8_t rgb_r = 0;
static uint8_t rgb_g = 0;
static uint8_t rgb_b = 0;
static bool rgb_dirty = false;
static bool feature_request_pending = false;
static uint8_t cached_face_style = SINPUT_FACE_XBOX;
static uint8_t cached_gamepad_type = SINPUT_TYPE_STANDARD;
static bool cached_has_motion = false;
static bool cached_has_touch = false;
// Touchpad geometry advertised in the SInput capability report (byte 16/17). SDL
// gates how many touchpads it exposes on touchpad_count — a device with two
// separate pads (Steam Controller 2: left+right) MUST advertise 2, or SDL reads
// only touchpad1 and drops the second pad. Default is the DualSense shape
// (1 pad, 2 fingers); per-device overrides set below in update_cached_device_info().
static uint8_t cached_touch_count = 1;
static uint8_t cached_finger_count = 2;
// Google Stadia Controller (BT 0x18D1:0x9400, USB CONTROLLER_STADIA). Matched
// in update_device_info() and reset on every lookup so no other controller is
// affected. Stadia has no touchpad, no IMU, no paddles — the feature report
// masks below are trimmed to its real buttons.
static bool cached_is_stadia = false;
static controller_layout_t cached_layout = LAYOUT_UNKNOWN;  // last native layout (for feature refresh)
static int16_t last_dev_addr = -1;  // Track connected device for auto feature report

// ============================================================================
// CONVERSION HELPERS
// ============================================================================

// Convert 8-bit axis (0-255, 128=center) to 16-bit signed (-32768 to 32767)
static inline int16_t convert_axis_to_s16(uint8_t value)
{
    return ((int16_t)value - 128) * 256;
}

// Convert 8-bit trigger (0-255) to 16-bit (0 to 32767)
static inline int16_t convert_trigger_to_s16(uint8_t value)
{
    return ((int16_t)value * 32767) / 255;
}

// Stadia-only trigger conversion: SDL3's SInput driver expects the trigger
// axes to span signed 16-bit -32768 (rest) .. 32767 (full pull). The generic
// helper maps 0..255 onto 0..32767, so a resting trigger (0) lands mid-range
// and Steam shows it as ~50% pulled. value 0 -> -32768, 255 -> 32767.
static inline int16_t convert_trigger_to_s16_stadia(uint8_t value)
{
    return (int16_t)((int32_t)value * 257 - 32768);
}

// Convert Joypad buttons to SInput button mask (32 buttons)
static uint32_t convert_buttons(uint32_t buttons)
{
    uint32_t sinput_buttons = 0;

    // Face buttons (Byte 0)
    if (cached_is_stadia) {
        // Stadia: SDL3 South/East/West/North bit order — A, B, X, Y at bits 0-3.
        if (buttons & JP_BUTTON_B1) sinput_buttons |= (1U << 0);  // A  (South)
        if (buttons & JP_BUTTON_B2) sinput_buttons |= (1U << 1);  // B  (East)
        if (buttons & JP_BUTTON_B3) sinput_buttons |= (1U << 2);  // X  (West)
        if (buttons & JP_BUTTON_B4) sinput_buttons |= (1U << 3);  // Y  (North)
    } else {
        if (buttons & JP_BUTTON_B1) sinput_buttons |= SINPUT_MASK_SOUTH;   // Cross/A
        if (buttons & JP_BUTTON_B2) sinput_buttons |= SINPUT_MASK_EAST;    // Circle/B
        if (buttons & JP_BUTTON_B3) sinput_buttons |= SINPUT_MASK_WEST;    // Square/X
        if (buttons & JP_BUTTON_B4) sinput_buttons |= SINPUT_MASK_NORTH;   // Triangle/Y
    }

    // D-pad (Byte 0)
    if (buttons & JP_BUTTON_DU) sinput_buttons |= SINPUT_MASK_DU;
    if (buttons & JP_BUTTON_DD) sinput_buttons |= SINPUT_MASK_DD;
    if (buttons & JP_BUTTON_DL) sinput_buttons |= SINPUT_MASK_DL;
    if (buttons & JP_BUTTON_DR) sinput_buttons |= SINPUT_MASK_DR;

    // Shoulders and triggers (Byte 1)
    if (buttons & JP_BUTTON_L1) sinput_buttons |= SINPUT_MASK_L1;
    if (buttons & JP_BUTTON_R1) sinput_buttons |= SINPUT_MASK_R1;
    if (!cached_is_stadia) {
        // Stadia: triggers report purely via analog lt/rt — no digital
        // dual-stage click bits (that made Steam fire M2/M3 on pull).
        if (buttons & JP_BUTTON_L2) sinput_buttons |= SINPUT_MASK_L2;
        if (buttons & JP_BUTTON_R2) sinput_buttons |= SINPUT_MASK_R2;
    }

    // Stick clicks (Byte 1)
    if (buttons & JP_BUTTON_L3) sinput_buttons |= SINPUT_MASK_L3;
    if (buttons & JP_BUTTON_R3) sinput_buttons |= SINPUT_MASK_R3;

    // System buttons (Byte 2)
    if (buttons & JP_BUTTON_S1) sinput_buttons |= SINPUT_MASK_BACK;    // Select/Back
    if (buttons & JP_BUTTON_S2) sinput_buttons |= SINPUT_MASK_START;   // Start/Options
    if (buttons & JP_BUTTON_A1) sinput_buttons |= SINPUT_MASK_GUIDE;   // Home/Guide
    if (buttons & JP_BUTTON_A2) sinput_buttons |= SINPUT_MASK_CAPTURE; // Capture/Share
    if (buttons & JP_BUTTON_A3) sinput_buttons |= SINPUT_MASK_MISC4;  // Mute/Assistant
    if (buttons & JP_BUTTON_A4) sinput_buttons |= SINPUT_MASK_MISC5;  // Misc 5

    // Extended buttons (paddles). Upper pair -> paddle 1, lower pair -> paddle 2
    // (controllers with four back paddles, e.g. Steam Controller 2).
    if (buttons & JP_BUTTON_L4) sinput_buttons |= SINPUT_MASK_L_PADDLE1;
    if (buttons & JP_BUTTON_R4) sinput_buttons |= SINPUT_MASK_R_PADDLE1;
    if (buttons & JP_BUTTON_L5) sinput_buttons |= SINPUT_MASK_L_PADDLE2;
    if (buttons & JP_BUTTON_R5) sinput_buttons |= SINPUT_MASK_R_PADDLE2;

    return sinput_buttons;
}

// Map generic aux buttons (input_event.aux_buttons) onto SInput's spare button
// slots. Used by inputs with more buttons than JP_BUTTON_* covers — e.g. the
// Atari Jaguar keypad's 12 keys. The chosen slots avoid every slot a Jaguar
// pad already uses (face/d-pad/shoulders/Start/Back) plus Guide (Steam grabs
// it) and Power, so all 12 land on distinct, bindable buttons. aux bit index
// i -> SInput button number below:
//   0:15  1:16  2:21  3:22  4:20  5:26  6:27  7:28  8:29  9:30  10:31  11:32
//
// NOTE: aux0..aux3 deliberately share SInput's four paddle slots with the
// JP_BUTTON_L4/R4/L5/R5 paddles mapped in convert_buttons() above. That is safe
// only because no device drives both: paddle controllers (Steam Controller 2,
// Xbox Elite) report no aux buttons, and aux-button devices (Jaguar keypad)
// have no paddles. If a future device has both, these four slots collide and
// the aux keys need remapping onto MISC slots instead.
static const uint32_t sinput_aux_slot[12] = {
    SINPUT_MASK_L_PADDLE1,  // aux0  -> Button 15
    SINPUT_MASK_R_PADDLE1,  // aux1  -> Button 16
    SINPUT_MASK_L_PADDLE2,  // aux2  -> Button 21
    SINPUT_MASK_R_PADDLE2,  // aux3  -> Button 22
    SINPUT_MASK_CAPTURE,    // aux4  -> Button 20
    SINPUT_MASK_MISC4,      // aux5  -> Button 26
    SINPUT_MASK_MISC5,      // aux6  -> Button 27
    SINPUT_MASK_MISC6,      // aux7  -> Button 28
    SINPUT_MASK_MISC7,      // aux8  -> Button 29
    SINPUT_MASK_MISC8,      // aux9  -> Button 30
    SINPUT_MASK_MISC9,      // aux10 -> Button 31
    SINPUT_MASK_MISC10,     // aux11 -> Button 32
};

static uint32_t convert_aux_buttons(uint32_t aux)
{
    uint32_t sinput_buttons = 0;
    for (int i = 0; i < 12; i++) {
        if (aux & (1u << i)) sinput_buttons |= sinput_aux_slot[i];
    }
    return sinput_buttons;
}

// ============================================================================
// DEVICE DETECTION
// ============================================================================

// Determine face style and gamepad type from device address, instance, and transport
static void update_device_info(uint8_t dev_addr, int8_t instance, input_transport_t transport,
                               controller_layout_t layout)
{
    // Default touchpad geometry (DualSense: 1 pad, 2 fingers). Devices with a
    // different pad layout (e.g. Steam Controller 2 = 2 pads) override below.
    // Reset every call so a prior 2-pad device doesn't leak into the next one.
    cached_touch_count = 1;
    cached_finger_count = 2;
    cached_is_stadia = false;

    // Google Stadia: match BEFORE any generic layout early-return so a stale
    // layout can never override it. BT: 0x18D1:0x9400; USB: CONTROLLER_STADIA.
    // Stadia has no touchpad, no IMU, no paddles — report as Xbox One.
    {
        bool is_stadia = false;
#ifdef ENABLE_BTSTACK
        if (transport != INPUT_TRANSPORT_USB) {
            bthid_device_t* bt_dev = bthid_get_device(dev_addr);
            if (bt_dev && bt_dev->vendor_id == 0x18D1 && bt_dev->product_id == 0x9400) {
                is_stadia = true;
            }
        }
#endif
#if (defined(CONFIG_USB_HOST) || defined(CONFIG_USB)) && !defined(DISABLE_USB_HOST)
        if (transport == INPUT_TRANSPORT_USB) {
            if (hid_get_ctrl_type(dev_addr, instance) == CONTROLLER_STADIA) {
                is_stadia = true;
            }
        }
#endif
        if (is_stadia) {
            cached_is_stadia = true;
            cached_gamepad_type = SINPUT_TYPE_XBOXONE;
            cached_face_style = SINPUT_FACE_XBOX;
            cached_has_motion = false;
            cached_has_touch = false;
            cached_touch_count = 0;
            cached_finger_count = 0;
            return;
        }
    }

    // Native controllers: determine face style from layout
    if (transport == INPUT_TRANSPORT_NATIVE && layout != LAYOUT_UNKNOWN) {
        if (layout == LAYOUT_GAMECUBE) {
            cached_face_style = SINPUT_FACE_GAMECUBE;
            cached_gamepad_type = SINPUT_TYPE_GAMECUBE;
        } else if (layout == LAYOUT_NINTENDO_N64) {
            // N64 isn't a canonical SInput type — fall back to STANDARD with
            // Nintendo face style (BAYX) so Steam shows correct button labels.
            cached_face_style = SINPUT_FACE_NINTENDO;
            cached_gamepad_type = SINPUT_TYPE_STANDARD;
        } else if (layout == LAYOUT_NINTENDO_4FACE) {
            // SNES isn't a canonical SInput type — STANDARD + Nintendo face.
            cached_face_style = SINPUT_FACE_NINTENDO;
            cached_gamepad_type = SINPUT_TYPE_STANDARD;
        } else if (layout == LAYOUT_PSX_DIGITAL ||
                   layout == LAYOUT_PSX_DUALSHOCK ||
                   layout == LAYOUT_PSX_DUALSHOCK2 ||
                   layout == LAYOUT_PSX_NEGCON ||
                   layout == LAYOUT_PSX_FLIGHTSTICK ||
                   layout == LAYOUT_PSX_GUNCON ||
                   layout == LAYOUT_PSX_JOGCON) {
            // PlayStation controllers: Sony face style (Cross/Circle/Square/Triangle)
            cached_face_style = SINPUT_FACE_SONY;
            cached_gamepad_type = SINPUT_TYPE_STANDARD;
        } else {
            cached_face_style = SINPUT_FACE_XBOX;
            cached_gamepad_type = SINPUT_TYPE_STANDARD;
        }
        return;
    }

#if (defined(CONFIG_USB_HOST) || defined(CONFIG_USB)) && !defined(DISABLE_USB_HOST)
    if (transport == INPUT_TRANSPORT_USB) {
        int ctrl_type = hid_get_ctrl_type(dev_addr, instance);
        switch (ctrl_type) {
            case CONTROLLER_DUALSHOCK3:
                cached_face_style = SINPUT_FACE_SONY;
                cached_gamepad_type = SINPUT_TYPE_PS3;
                return;
            case CONTROLLER_DUALSHOCK4:
            case CONTROLLER_PSCLASSIC:
                cached_face_style = SINPUT_FACE_SONY;
                cached_gamepad_type = SINPUT_TYPE_PS4;
                return;
            case CONTROLLER_DUALSENSE:
                cached_face_style = SINPUT_FACE_SONY;
                cached_gamepad_type = SINPUT_TYPE_PS5;
                return;
            case CONTROLLER_SWITCH:
                cached_face_style = SINPUT_FACE_NINTENDO;
                cached_gamepad_type = SINPUT_TYPE_SWITCH_PRO;
                return;
            case CONTROLLER_SWITCH2: {
                uint16_t vid, pid;
                tuh_vid_pid_get(dev_addr, &vid, &pid);
                if (pid == 0x2073) {  // NSO GameCube Controller
                    cached_face_style = SINPUT_FACE_GAMECUBE;
                    cached_gamepad_type = SINPUT_TYPE_GAMECUBE;
                } else {
                    cached_face_style = SINPUT_FACE_NINTENDO;
                    cached_gamepad_type = SINPUT_TYPE_SWITCH_PRO;
                }
                return;
            }
            case CONTROLLER_GAMECUBE:
                cached_face_style = SINPUT_FACE_GAMECUBE;
                cached_gamepad_type = SINPUT_TYPE_GAMECUBE;
                return;
            case CONTROLLER_STEAM_2:  // touchpad + gyro → PS5/DualSense SInput type
                cached_face_style = SINPUT_FACE_SONY;
                cached_gamepad_type = SINPUT_TYPE_PS5;
                cached_touch_count = 2;   // two separate pads (left + right)
                cached_finger_count = 1;  // one finger each
                return;
            default:
                cached_face_style = SINPUT_FACE_XBOX;
                cached_gamepad_type = SINPUT_TYPE_STANDARD;
                cached_touch_count = 1;
                cached_finger_count = 2;
                return;
        }
    }
#endif

#ifdef ENABLE_BTSTACK
    // Try BT lookup — some BT drivers don't set transport on the event,
    // so attempt this for any non-USB transport (including NONE)
    if (transport != INPUT_TRANSPORT_USB) {
        bthid_device_t* bt_dev = bthid_get_device(dev_addr);
        if (bt_dev) {
            switch (bt_dev->vendor_id) {
                case 0x054C:  // Sony
                    cached_face_style = SINPUT_FACE_SONY;
                    if (bt_dev->product_id == 0x0268) {
                        cached_gamepad_type = SINPUT_TYPE_PS3;
                    } else if (bt_dev->product_id == 0x0CE6 ||
                               bt_dev->product_id == 0x0DF2) {
                        cached_gamepad_type = SINPUT_TYPE_PS5;
                    } else {
                        cached_gamepad_type = SINPUT_TYPE_PS4;
                    }
                    return;
                case 0x057E:  // Nintendo
                    if (bt_dev->product_id == 0x2073) {  // NSO GameCube Controller
                        cached_face_style = SINPUT_FACE_GAMECUBE;
                        cached_gamepad_type = SINPUT_TYPE_GAMECUBE;
                    } else {
                        cached_face_style = SINPUT_FACE_NINTENDO;
                        cached_gamepad_type = SINPUT_TYPE_SWITCH_PRO;
                    }
                    return;
                case 0x045E:  // Microsoft
                    cached_face_style = SINPUT_FACE_XBOX;
                    cached_gamepad_type = SINPUT_TYPE_XBOXONE;
                    return;
                case 0x28DE:  // Valve — Steam Controller 2. Report as PS5/DualSense
                    // type: it's the closest canonical SInput type with a touchpad
                    // (+ gyro), so testers render the touchpad visual.
                    cached_face_style = SINPUT_FACE_SONY;
                    cached_gamepad_type = SINPUT_TYPE_PS5;
                    cached_touch_count = 2;   // two separate pads (left + right)
                    cached_finger_count = 1;  // one finger each
                    return;
                default:
                    cached_face_style = SINPUT_FACE_XBOX;
                    cached_gamepad_type = SINPUT_TYPE_STANDARD;
                    cached_touch_count = 1;
                    cached_finger_count = 2;
                    return;
            }
        }
    }
#endif
}

// ============================================================================
// MODE INTERFACE IMPLEMENTATION
// ============================================================================

static void sinput_mode_init(void)
{
    memset(&sinput_report, 0, sizeof(sinput_report));

    // Set report ID
    sinput_report.report_id = SINPUT_REPORT_ID_INPUT;

    // Set neutral analog values (center = 0 for signed 16-bit)
    sinput_report.lx = 0;
    sinput_report.ly = 0;
    sinput_report.rx = 0;
    sinput_report.ry = 0;
    sinput_report.lt = 0;
    sinput_report.rt = 0;

    // Clear rumble state
    rumble_left = 0;
    rumble_right = 0;
}

static bool sinput_mode_is_ready(void)
{
    return tud_hid_n_ready(ITF_NUM_HID_GAMEPAD);
}

// Emit keyboard + consumer-control reports on the SInput keyboard interface.
// Both report IDs share one HID IN endpoint, so we send at most one report per
// call (whichever changed, keyboard first) and rely on repeated task ticks to
// flush the other. No-op on ESP32 (composite keyboard iface not present).
static uint8_t  sinput_last_kb[8] = {0};
static uint16_t sinput_last_consumer = 0;

static void sinput_send_kbd_consumer(const input_event_t* event)
{
#ifndef PLATFORM_ESP32
    if (!tud_hid_n_ready(ITF_NUM_HID_KEYBOARD)) return;

    // Keyboard (report ID 1): [modifier][reserved][k0..k5]
    uint8_t kb[8] = {0};
    kb[0] = event->kb_modifier;
    for (int i = 0; i < 6; i++) kb[2 + i] = event->kb_keys[i];
    if (memcmp(kb, sinput_last_kb, sizeof(kb)) != 0) {
        if (tud_hid_n_report(ITF_NUM_HID_KEYBOARD, SINPUT_KB_REPORT_ID_KEYBOARD, kb, sizeof(kb))) {
            memcpy(sinput_last_kb, kb, sizeof(kb));
        }
        return;  // one report per call (shared endpoint)
    }

    // Consumer control (report ID 2): 16-bit usage selector
    if (event->consumer_usage != sinput_last_consumer) {
        uint8_t cons[2] = { (uint8_t)(event->consumer_usage & 0xFF),
                            (uint8_t)((event->consumer_usage >> 8) & 0xFF) };
        if (tud_hid_n_report(ITF_NUM_HID_KEYBOARD, SINPUT_KB_REPORT_ID_CONSUMER, cons, sizeof(cons))) {
            sinput_last_consumer = event->consumer_usage;
        }
    }
#else
    (void)event;
#endif
}

static bool sinput_mode_send_report(uint8_t player_index,
                                     const input_event_t* event,
                                     const profile_output_t* profile_out,
                                     uint32_t buttons)
{
    (void)player_index;

    // Typing-only device (real keyboard or KEY.INJECT): keyboard/consumer
    // report on the keyboard interface, nothing for the gamepad. Without this
    // branch a pure KEYBOARD event fell through to the gamepad build and its
    // keys never reached the host.
    if (event->type == INPUT_TYPE_KEYBOARD) {
        sinput_send_kbd_consumer(event);
        return true;
    }

    // Relative pointers (e.g. PlayStation Mouse) go out the SInput composite's
    // mouse interface, not the gamepad report.
    if (event->type == INPUT_TYPE_MOUSE) {
#ifdef PLATFORM_ESP32
        // ESP32 SInput has no mouse interface (FIFO limit). A plain mouse stops
        // here; a MouthPad-style device still presents as a gamepad (fall through).
        if (!event->as_gamepad) return false;
#else
        // Mouse report is best-effort: emit it only if the mouse endpoint is
        // ready. For an as_gamepad device (MouthPad), a busy mouse endpoint must
        // NOT block the gamepad report below — that was causing zero gamepad
        // output, since the MouthPad streams fast enough that the mouse endpoint
        // is frequently busy. A plain mouse (no gamepad) still bails if not ready.
        if (tud_hid_n_ready(ITF_NUM_HID_MOUSE)) {
            // 16-bit mouse report (see sinput_mouse_report_t / descriptor) so the
            // full int16 delta range is preserved — the fixed-8-bit
            // tud_hid_n_mouse_report() helper would clip high-resolution pointers.
            uint8_t mb = 0;
            if (event->buttons & JP_BUTTON_B1) mb |= MOUSE_BUTTON_LEFT;
            if (event->buttons & JP_BUTTON_B2) mb |= MOUSE_BUTTON_RIGHT;
            if (event->buttons & JP_BUTTON_B3) mb |= MOUSE_BUTTON_MIDDLE;
            sinput_mouse_report_t mr = {
                .buttons = mb,
                .x       = event->delta_x,
                .y       = event->delta_y,
                .wheel   = event->delta_wheel,
                .pan     = 0,
            };
            tud_hid_n_report(ITF_NUM_HID_MOUSE, 0, (const uint8_t*)&mr, sizeof(mr));
            // A mouse-type device (e.g. MouthPad) may also carry keyboard/consumer
            // reports — emit those on the keyboard interface too.
            sinput_send_kbd_consumer(event);
        } else if (!event->as_gamepad) {
            return false;   // plain mouse, endpoint busy — nothing else to do
        }
        // A MouthPad-style device also presents as a gamepad: pointing → cursor
        // (above), touch sectors → left stick, gestures → buttons (below). Fall
        // through to the gamepad build. Plain mice (as_gamepad == false) stop here.
        if (!event->as_gamepad) return true;
#endif
    }

    // Update device face style from connected controller
    uint8_t prev_type = cached_gamepad_type;
    bool prev_is_stadia = cached_is_stadia;
    cached_layout = event->layout;   // remember for the feature-response refresh
    update_device_info(event->dev_addr, event->instance, event->transport, event->layout);

    // Track capabilities from input device
    bool prev_motion = cached_has_motion;
    bool prev_touch = cached_has_touch;
    cached_has_motion = event->has_motion;
    cached_has_touch = event->has_touch;
    if (cached_is_stadia) {
        // Stadia has no IMU and no touchpad — the detection above forced these
        // false, but the event copy would undo that. Re-assert.
        cached_has_motion = false;
        cached_has_touch = false;
    }

    // Send feature report when device changes (new address, different type,
    // or capability change). BT controllers reuse conn_index slots, so
    // address alone is not sufficient to detect a new device.
    if (event->dev_addr != last_dev_addr ||
        cached_gamepad_type != prev_type ||
        cached_is_stadia != prev_is_stadia ||
        cached_has_motion != prev_motion ||
        cached_has_touch != prev_touch) {
        last_dev_addr = event->dev_addr;
        feature_request_pending = true;
    }

    // Convert buttons to SInput format (32-bit across 4 bytes). Aux buttons
    // (e.g. Jaguar keypad) land on SInput's spare paddle/misc slots.
    uint32_t sinput_buttons = convert_buttons(buttons) | convert_aux_buttons(event->aux_buttons);
    sinput_report.buttons[0] = (sinput_buttons >>  0) & 0xFF;
    sinput_report.buttons[1] = (sinput_buttons >>  8) & 0xFF;
    sinput_report.buttons[2] = (sinput_buttons >> 16) & 0xFF;
    sinput_report.buttons[3] = (sinput_buttons >> 24) & 0xFF;

    // Convert analog sticks (8-bit 0-255 → 16-bit signed)
    sinput_report.lx = convert_axis_to_s16(profile_out->left_x);
    sinput_report.ly = convert_axis_to_s16(profile_out->left_y);
    sinput_report.rx = convert_axis_to_s16(profile_out->right_x);
    sinput_report.ry = convert_axis_to_s16(profile_out->right_y);

    // Convert triggers (8-bit 0-255 → 16-bit)
    // Stadia: signed range -32768 (rest) .. 32767 (full pull); everything
    // else keeps the 0..32767 mapping.
    if (cached_is_stadia) {
        sinput_report.lt = convert_trigger_to_s16_stadia(profile_out->l2_analog);
        sinput_report.rt = convert_trigger_to_s16_stadia(profile_out->r2_analog);
    } else {
        sinput_report.lt = convert_trigger_to_s16(profile_out->l2_analog);
        sinput_report.rt = convert_trigger_to_s16(profile_out->r2_analog);
    }

    // IMU timestamp (microseconds since boot)
    sinput_report.imu_timestamp = platform_time_us();

    // IMU data - passthrough from input controller if available
    if (event->has_motion) {
        // Canonical SDL frame -> SInput device frame: inverse of the input
        // transform (-x,+z,-y), i.e. native = (-sx, -sz, +sy). Round-trips to
        // identity for SInput->SInput; makes DS5/DS4->SInput axes correct.
        sinput_report.accel_x = imu_negate_s16(event->accel[0]);
        sinput_report.accel_y = imu_negate_s16(event->accel[2]);
        sinput_report.accel_z = event->accel[1];
        sinput_report.gyro_x = imu_negate_s16(event->gyro[0]);
        sinput_report.gyro_y = imu_negate_s16(event->gyro[2]);
        sinput_report.gyro_z = event->gyro[1];
    } else {
        sinput_report.accel_x = 0;
        sinput_report.accel_y = 0;
        sinput_report.accel_z = 0;
        sinput_report.gyro_x = 0;
        sinput_report.gyro_y = 0;
        sinput_report.gyro_z = 0;
    }

    // Touchpad data — SDL3 reads pressure as Uint16 and divides by 32768.0f to
    // normalize to [0,1]. 0xFFFF would saturate to 2.0; cap at 0x7FFF (32767).
    if (event->has_touch) {
        int16_t t1x = event->touch[0].active ? touch_norm_to_s16(event->touch[0].x) : 0;
        int16_t t1y = event->touch[0].active ? touch_norm_to_s16(event->touch[0].y) : 0;
        uint16_t t1p = event->touch[0].active ? 0x7FFF : 0;
        memcpy(sinput_report.touchpad1, &t1x, 2);
        memcpy(sinput_report.touchpad1 + 2, &t1y, 2);
        memcpy(sinput_report.touchpad1 + 4, &t1p, 2);

        int16_t t2x = event->touch[1].active ? touch_norm_to_s16(event->touch[1].x) : 0;
        int16_t t2y = event->touch[1].active ? touch_norm_to_s16(event->touch[1].y) : 0;
        uint16_t t2p = event->touch[1].active ? 0x7FFF : 0;
        memcpy(sinput_report.touchpad2, &t2x, 2);
        memcpy(sinput_report.touchpad2 + 2, &t2y, 2);
        memcpy(sinput_report.touchpad2 + 4, &t2p, 2);
    } else {
        memset(sinput_report.touchpad1, 0, 6);
        memset(sinput_report.touchpad2, 0, 6);
    }

    // Battery status — SInput plug_status enum (verified against SDL3
    // SDL_hidapi_sinput.c switch at data[1]):
    //   0 = UNKNOWN — SDL skips SDL_SendJoystickPowerInfo entirely (no indicator)
    //   1 = NO_BATTERY — SDL reports NO_BATTERY at 0%, which Steam renders as a
    //       depleted/"low 0%" battery (bad for a wired adapter with no battery)
    //   2 = CHARGING, 3 = CHARGED (100%), 4 = ON_BATTERY
    // event->battery_level is already 0-100 percent. Wired/no-battery devices use
    // 0 so Steam shows no battery indicator at all (was 1 -> showed "low 0%").
    sinput_report.charge_level = event->battery_level;
    if (event->battery_charging) {
        sinput_report.plug_status = (event->battery_level >= 100) ? 3 : 2;
    } else if (event->battery_level > 0) {
        sinput_report.plug_status = 4;
    } else {
        sinput_report.plug_status = 0;   // unknown -> SDL/Steam shows no battery
    }

    // Send report on gamepad interface (skip report_id byte since TinyUSB handles it)
    return tud_hid_n_report(ITF_NUM_HID_GAMEPAD, SINPUT_REPORT_ID_INPUT,
                            ((uint8_t*)&sinput_report) + 1,
                            sizeof(sinput_report) - 1);
}

static void sinput_mode_handle_output(uint8_t report_id, const uint8_t* data, uint16_t len)
{
    // Handle report ID in buffer (interrupt OUT endpoint case)
    // When report_id=0, the actual report ID may be the first byte of data
    if (report_id == 0 && len > 0 && data[0] == SINPUT_REPORT_ID_OUTPUT) {
        // Report ID is in buffer, skip it
        report_id = data[0];
        data = data + 1;
        len = len - 1;
    }

    // Handle output report (rumble, LEDs)
    if (report_id != SINPUT_REPORT_ID_OUTPUT || len < 2) {
        return;
    }

    uint8_t command = data[0];

    switch (command) {
        case SINPUT_CMD_HAPTIC:
            // Haptic command format (Type 2):
            // data[1] = type (should be 2)
            // data[2] = left amplitude
            // data[3] = left brake
            // data[4] = right amplitude
            // data[5] = right brake
            if (len >= 6 && data[1] == 2) {
                uint8_t new_left = data[2];
                uint8_t new_right = data[4];
                // Only mark dirty if values actually changed
                if (new_left != rumble_left || new_right != rumble_right) {
                    rumble_left = new_left;
                    rumble_right = new_right;
                    rumble_dirty = true;
                }
            }
            break;

        case SINPUT_CMD_PLAYER_LED:
            // Player LED command: data[1] = player number (1-4)
            if (len >= 2) {
                uint8_t new_led = data[1];
                if (new_led != player_led) {
                    player_led = new_led;
                    player_led_dirty = true;
                }
            }
            break;

        case SINPUT_CMD_FEATURES:
            // Feature request - queue a response
            feature_request_pending = true;
            break;

        case SINPUT_CMD_RGB_LED:
            // RGB LED command: data[1] = R, data[2] = G, data[3] = B
            if (len >= 4) {
                if (data[1] != rgb_r || data[2] != rgb_g || data[3] != rgb_b) {
                    rgb_r = data[1];
                    rgb_g = data[2];
                    rgb_b = data[3];
                    rgb_dirty = true;
                }
            }
            break;

        default:
            break;
    }
}

static uint8_t sinput_mode_get_rumble(void)
{
    // Return max of left/right rumble
    return (rumble_left > rumble_right) ? rumble_left : rumble_right;
}

static bool sinput_mode_get_feedback(output_feedback_t* fb)
{
    if (!fb) return false;
    if (!rumble_dirty && !rgb_dirty && !player_led_dirty) return false;

    fb->rumble_left = rumble_left;
    fb->rumble_right = rumble_right;
    fb->led_player = player_led;
    fb->led_r = rgb_r;
    fb->led_g = rgb_g;
    fb->led_b = rgb_b;
    fb->dirty = true;

    rumble_dirty = false;
    rgb_dirty = false;
    player_led_dirty = false;

    return true;
}

static const uint8_t* sinput_mode_get_device_descriptor(void)
{
    return (const uint8_t*)&sinput_device_descriptor;
}

static const uint8_t* sinput_mode_get_config_descriptor(void)
{
    // Composite config descriptor is built in usbd.c (desc_configuration_sinput)
    return NULL;
}

static const uint8_t* sinput_mode_get_report_descriptor(void)
{
    return sinput_report_descriptor;
}

// Build the 63-byte SInput feature-response payload (command echo + 24-byte
// capability struct + zero pad), refreshing device info from player 0 first so
// the caps reflect the connected controller. Transport-neutral: the caller
// sends it (USB input report ID 2, or BLE input report ID 2).
// Diagnostic: feature responses built since boot. A climbing count while a
// controller is steadily connected means feature_request_pending is flapping
// (feature reports interleave into the input stream → visible stream hiccups).
volatile uint32_t g_sinput_feature_count = 0;
uint32_t sinput_get_feature_count(void) { return g_sinput_feature_count; }

// Diagnostic: report the values that drive the SInput identity SDL reads, so we
// can see over CDC (not UART printf) why a device resolves to a given type.
void sinput_get_debug_info(char* buf, int len)
{
    int p0_dev = (playersCount > 0) ? players[0].dev_addr : -1;
    int p0_inst = (playersCount > 0) ? players[0].instance : -1;
    int p0_tr = (playersCount > 0) ? (int)players[0].transport : -1;
    int ctrl = -1, steam2 = -1;
#if (defined(CONFIG_USB_HOST) || defined(CONFIG_USB)) && !defined(DISABLE_USB_HOST)
    if (p0_dev >= 0) ctrl = hid_get_ctrl_type((uint8_t)p0_dev, (uint8_t)p0_inst);
    steam2 = CONTROLLER_STEAM_2;  // registry enum only exists in USB-host builds
#endif
    snprintf(buf, len,
        "players=%d p0.dev=%d inst=%d transport=%d ctrl_type=%d STEAM2=%d "
        "cached: type=%d face=%d touch=%d tpcount=%d",
        playersCount, p0_dev, p0_inst, p0_tr, ctrl, steam2,
        cached_gamepad_type, cached_face_style, cached_has_touch, cached_touch_count);
}

uint16_t sinput_build_feature_response(uint8_t feature_response[63])
{
    g_sinput_feature_count++;
    // Refresh device info from player 0 before building response
    if (playersCount > 0 && players[0].dev_addr >= 0) {
        update_device_info((uint8_t)players[0].dev_addr,
                           (int8_t)players[0].instance,
                           players[0].transport,
                           cached_layout);   // native pads need the real layout, not UNKNOWN
    }

    // Build the feature response framed exactly as SDL's SInput HIDAPI driver
    // expects. RetrieveSDLFeatures() requires the reply to be a full 64-byte
    // packet where (on the host, via hidapi):
    //   data[0] = report ID (0x02)
    //   data[1] = command echo (0x02 = FEATURES)
    //   data[2..25] = the 24-byte feature struct
    // hidapi prepends the report ID, so the payload we hand TinyUSB (after the
    // report ID) must be [command echo][24-byte struct][zero pad] = 63 bytes,
    // making the on-wire packet 64 bytes. Sending just the 24-byte struct (the
    // old behavior) made the handshake fail — SDL then dropped the SInput
    // driver and the device fell back to an unmapped generic joystick, which is
    // why Steam "detected" it but no buttons worked.
    //
    // 24-byte struct layout (f[0] == data[2] on the host):
    // Bytes 0-1:   Protocol version (uint16 LE)
    // Byte 2:      Capability flags 1 (bit0=rumble,1=playerLED,2=accel,3=gyro,
    //              4=LX,5=RX,6=LT,7=RT)
    // Byte 3:      Capability flags 2 (bit0=touchpad,1=RGB LED,2=handheld)
    // Byte 4:      Gamepad type
    // Byte 5:      Upper 3 bits=face style, lower 5 bits=sub product
    // Bytes 6-7:   Polling rate micros (uint16 LE)
    // Bytes 8-9:   Accel range (uint16 LE)
    // Bytes 10-11: Gyro range (uint16 LE)
    // Bytes 12-15: Button usage masks
    // Byte 16:     Touchpad count
    // Byte 17:     Touchpad finger count
    // Bytes 18-23: Serial number (6 bytes)
    memset(feature_response, 0, 63);
    feature_response[0] = SINPUT_CMD_FEATURES;  // command echo → host data[1]
    uint8_t* f = &feature_response[1];          // 24-byte struct → host data[2]+

    // Protocol version 1.0
    f[0] = 0x00;
    f[1] = 0x01;

    // Capability flags 1: bit 0=rumble, bit 1=player LED, bit 2=accel, bit 3=gyro,
    //                     bit 4=LX/LY stick, bit 5=RX/RY stick,
    //                     bit 6=LT analog trigger, bit 7=RT analog trigger
    // SDL3's SInput driver reads stick/trigger presence from bits 4-7 here, not
    // from the input report — without these set, Steam reports 0 axes.
    f[2] = 0xF3;  // rumble + player LED + both sticks + both triggers
    if (cached_has_motion) {
        f[2] |= 0x0C;  // bit 2 = accel, bit 3 = gyro
    }

    // Capability flags 2: bit 0=touchpad, bit 1=RGB LED, bit 2=is_handheld
    // SDL3 gates touchpad processing on bit 0 — touchpad_count at byte 16 is
    // ignored without it.
    // Stadia: no touchpad and no RGB LED — advertise neither (0x00).
    f[3] = cached_is_stadia ? 0x00 : 0x02;  // non-Stadia: bit 1 = RGB LED always
    if (cached_has_touch) {
        f[3] |= 0x01;  // bit 0 = touchpad supported
    }

    // Gamepad type (from connected device)
    f[4] = cached_gamepad_type;

    // Face style (from connected device) | sub product (0)
    f[5] = (cached_face_style << 5);

    // Polling rate: 1000 microseconds (1000Hz) — matches the 1ms HID endpoint
    // bInterval. SDL also derives its gyro/accel sensor rate from this value.
    f[6] = 0xE8;  // 1000 & 0xFF
    f[7] = 0x03;  // 1000 >> 8

    // Accel/Gyro ranges (uint16 LE): 0 = not supported
    if (cached_has_motion) {
        // Accel range: 4 (+/- 4G, typical for DS4/DS5)
        f[8] = 4;
        f[9] = 0;
        // Gyro range: 2000 (+/- 2000 dps, typical for DS4/DS5)
        f[10] = 0xD0;  // 2000 & 0xFF
        f[11] = 0x07;  // 2000 >> 8
    } else {
        f[8] = 0;
        f[9] = 0;
        f[10] = 0;
        f[11] = 0;
    }

    // Button usage masks: which buttons are active per byte
    // Byte 0: EAST|SOUTH|NORTH|WEST|DU|DD|DL|DR = all 8 bits
    f[12] = 0xFF;
    // Byte 1: L3|R3|L1|R1|L2|R2|L_PADDLE1|R_PADDLE1 = all 8 bits
    // Stadia: keep only L3|R3|L1|R1 (0x0F) — clears digital L2/R2 (triggers
    // report via analog lt/rt only) and the nonexistent paddles.
    f[13] = cached_is_stadia ? 0x0F : 0xFF;
    // Byte 2: START|BACK|GUIDE|CAPTURE = lower 4 bits
    // (Stadia: already clears the unused lower paddles and touchpad clicks.)
    f[14] = 0x0F;
    // Byte 3: MISC4 (mute/assistant) + MISC5
    // Stadia: MISC4 only — Google Assistant is JP_BUTTON_A3 -> SINPUT_MASK_MISC4;
    // the pad uses no JP_BUTTON_A4, so clear MISC5.
    f[15] = cached_is_stadia ? 0x02 : 0x06;

    // Touchpad — count is device-driven: SC2 has two separate pads (left+right),
    // DualSense has one pad with two fingers. SDL exposes exactly touchpad_count
    // pads, so a wrong "1" here would drop the SC2's right pad.
    if (cached_has_touch) {
        f[16] = cached_touch_count;
        f[17] = cached_finger_count;
    } else {
        f[16] = 0;  // no touchpads
        f[17] = 0;
    }

    // Serial number from board unique ID (last 6 bytes of 8-byte ID)
    uint8_t board_id[8];
    platform_get_unique_id(board_id, sizeof(board_id));
    f[18] = board_id[2];
    f[19] = board_id[3];
    f[20] = board_id[4];
    f[21] = board_id[5];
    f[22] = board_id[6];
    f[23] = board_id[7];

    return 63;
}

// Send the pending feature response over USB (input report ID 2).
static void sinput_mode_task(void)
{
    if (!feature_request_pending) return;
    if (!tud_hid_n_ready(ITF_NUM_HID_GAMEPAD)) return;
    feature_request_pending = false;

    uint8_t feature_response[63];
    sinput_build_feature_response(feature_response);
    tud_hid_n_report(ITF_NUM_HID_GAMEPAD, SINPUT_REPORT_ID_FEATURES,
                     feature_response, 63);
}

// Take a pending feature response for a non-USB transport (BLE SInput mode).
// Fills out[63]/len and clears the pending flag; returns false if none pending.
bool sinput_feature_response_take(uint8_t out[63], uint16_t* len)
{
    if (!feature_request_pending) return false;
    feature_request_pending = false;
    *len = sinput_build_feature_response(out);
    return true;
}

// Build a full 64-byte SInput input report from a router output event, for the
// BLE SInput device mode (which polls router_get_output instead of using the
// USB push/profile pipeline). Mirrors the field mapping in
// sinput_mode_send_report(). Shared device-info/feature state is fine because
// only one transport (USB or BLE) is the active SInput output at a time.
void sinput_report_build_from_event(sinput_report_t* out, const input_event_t* event)
{
    memset(out, 0, sizeof(*out));
    out->report_id = SINPUT_REPORT_ID_INPUT;

    uint8_t prev_type = cached_gamepad_type;
    bool prev_is_stadia = cached_is_stadia;
    bool prev_motion = cached_has_motion;
    bool prev_touch = cached_has_touch;
    cached_layout = event->layout;
    update_device_info(event->dev_addr, event->instance, event->transport, event->layout);
    cached_has_motion = event->has_motion;
    cached_has_touch = event->has_touch;
    if (cached_is_stadia) {
        // Stadia has no IMU and no touchpad — re-assert after the event copy.
        cached_has_motion = false;
        cached_has_touch = false;
    }
    if (event->dev_addr != last_dev_addr || cached_gamepad_type != prev_type ||
        cached_is_stadia != prev_is_stadia ||
        cached_has_motion != prev_motion || cached_has_touch != prev_touch) {
        last_dev_addr = event->dev_addr;
        feature_request_pending = true;
    }

    uint32_t sinput_buttons = convert_buttons(event->buttons);
    out->buttons[0] = (sinput_buttons >>  0) & 0xFF;
    out->buttons[1] = (sinput_buttons >>  8) & 0xFF;
    out->buttons[2] = (sinput_buttons >> 16) & 0xFF;
    out->buttons[3] = (sinput_buttons >> 24) & 0xFF;

    out->lx = convert_axis_to_s16(event->analog[ANALOG_LX]);
    out->ly = convert_axis_to_s16(event->analog[ANALOG_LY]);
    out->rx = convert_axis_to_s16(event->analog[ANALOG_RX]);
    out->ry = convert_axis_to_s16(event->analog[ANALOG_RY]);
    // Stadia: signed trigger range (-32768 rest .. 32767 full pull).
    if (cached_is_stadia) {
        out->lt = convert_trigger_to_s16_stadia(event->analog[ANALOG_L2]);
        out->rt = convert_trigger_to_s16_stadia(event->analog[ANALOG_R2]);
    } else {
        out->lt = convert_trigger_to_s16(event->analog[ANALOG_L2]);
        out->rt = convert_trigger_to_s16(event->analog[ANALOG_R2]);
    }

    out->imu_timestamp = platform_time_us();
    if (event->has_motion) {
        out->accel_x = event->accel[0];
        out->accel_y = event->accel[1];
        out->accel_z = event->accel[2];
        out->gyro_x = event->gyro[0];
        out->gyro_y = event->gyro[1];
        out->gyro_z = event->gyro[2];
    }

    if (event->has_touch) {
        int16_t t1x = event->touch[0].active ? touch_norm_to_s16(event->touch[0].x) : 0;
        int16_t t1y = event->touch[0].active ? touch_norm_to_s16(event->touch[0].y) : 0;
        uint16_t t1p = event->touch[0].active ? 0x7FFF : 0;
        memcpy(out->touchpad1, &t1x, 2);
        memcpy(out->touchpad1 + 2, &t1y, 2);
        memcpy(out->touchpad1 + 4, &t1p, 2);
        int16_t t2x = event->touch[1].active ? touch_norm_to_s16(event->touch[1].x) : 0;
        int16_t t2y = event->touch[1].active ? touch_norm_to_s16(event->touch[1].y) : 0;
        uint16_t t2p = event->touch[1].active ? 0x7FFF : 0;
        memcpy(out->touchpad2, &t2x, 2);
        memcpy(out->touchpad2 + 2, &t2y, 2);
        memcpy(out->touchpad2 + 4, &t2p, 2);
    }

    out->charge_level = event->battery_level;
    if (event->battery_charging) {
        out->plug_status = (event->battery_level >= 100) ? 3 : 2;
    } else if (event->battery_level > 0) {
        out->plug_status = 4;
    } else {
        out->plug_status = 0;   // unknown -> SDL/Steam shows no battery
    }
}

// Feed a received SInput output report (ID 3: haptic/LED/features request) from
// a non-USB transport (BLE). Reuses the USB output handler.
void sinput_output_received(const uint8_t* data, uint16_t len)
{
    sinput_mode_handle_output(SINPUT_REPORT_ID_OUTPUT, data, len);
}

// Rumble amplitudes from the last haptic output report (for the BLE path to
// forward to the connected input controller).
void sinput_get_rumble_lr(uint8_t* left, uint8_t* right)
{
    if (left)  *left  = rumble_left;
    if (right) *right = rumble_right;
}

// ============================================================================
// MODE EXPORT
// ============================================================================

const usbd_mode_t sinput_mode = {
    .name = "SInput",
    .mode = USB_OUTPUT_MODE_SINPUT,

    .get_device_descriptor = sinput_mode_get_device_descriptor,
    .get_config_descriptor = sinput_mode_get_config_descriptor,
    .get_report_descriptor = sinput_mode_get_report_descriptor,

    .init = sinput_mode_init,
    .send_report = sinput_mode_send_report,
    .is_ready = sinput_mode_is_ready,

    .handle_output = sinput_mode_handle_output,
    .get_rumble = sinput_mode_get_rumble,
    .get_feedback = sinput_mode_get_feedback,
    .get_report = NULL,
    .get_class_driver = NULL,
    .task = sinput_mode_task,
};
