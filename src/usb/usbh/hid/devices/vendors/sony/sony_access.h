// sony_access.h - PlayStation Access controller (CFI-ZAC1, 054C:0E5F)
//
// Shared by the USB driver (sony_access.c) and the Bluetooth driver
// (access_bt.c).
//
// The report has the DualSense's ID and starts with the same sticks, triggers
// and buttons, but the rest is different: where a DualSense has gyro and touch,
// the Access has its raw buttons and expansion ports. It must not go through the
// DualSense drivers. They would read those bytes as motion and touch, and send a
// DualSense output report, which the Access does not use.
//
// The sticks, triggers and buttons read here are the ones the controller has
// already mapped with its active profile, so a player's own layout is kept.
// A button the profile leaves unassigned sends nothing.
//
// Input only. The LEDs need an output report of their own, and that report also
// carries a control field that can damage the stored profiles.
//
// Layout: https://github.com/nsfm/dualsense-ts/blob/main/DUALSENSE_ACCESS.md
#ifndef SONY_ACCESS_HEADER_H
#define SONY_ACCESS_HEADER_H

#include "core/buttons.h"
#include "core/input_event.h"
#include <stdbool.h>
#include <stdint.h>

#define SONY_ACCESS_VID 0x054C
#define SONY_ACCESS_PID 0x0E5F

// Offsets into the full report body: after the report ID on USB, and after the
// report ID and the sequence byte on Bluetooth.
#define SONY_ACCESS_BODY_BUTTONS 7
#define SONY_ACCESS_BODY_BATTERY 36
#define SONY_ACCESS_BODY_MIN     (SONY_ACCESS_BODY_BATTERY + 1)

static inline bool sony_access_is_device(uint16_t vid, uint16_t pid)
{
    return vid == SONY_ACCESS_VID && pid == SONY_ACCESS_PID;
}

// Three button bytes, in the DualSense's order.
static inline uint32_t sony_access_buttons(const uint8_t b[3])
{
    uint8_t hat = b[0] & 0x0F;  // 0=N, clockwise to 7=NW, 8=released
    uint32_t buttons = 0;

    if (hat == 0 || hat == 1 || hat == 7) buttons |= JP_BUTTON_DU;
    if (hat >= 1 && hat <= 3)             buttons |= JP_BUTTON_DR;
    if (hat >= 3 && hat <= 5)             buttons |= JP_BUTTON_DD;
    if (hat >= 5 && hat <= 7)             buttons |= JP_BUTTON_DL;

    if (b[0] & 0x10) buttons |= JP_BUTTON_B3;  // Square
    if (b[0] & 0x20) buttons |= JP_BUTTON_B1;  // Cross
    if (b[0] & 0x40) buttons |= JP_BUTTON_B2;  // Circle
    if (b[0] & 0x80) buttons |= JP_BUTTON_B4;  // Triangle

    if (b[1] & 0x01) buttons |= JP_BUTTON_L1;
    if (b[1] & 0x02) buttons |= JP_BUTTON_R1;
    if (b[1] & 0x04) buttons |= JP_BUTTON_L2;
    if (b[1] & 0x08) buttons |= JP_BUTTON_R2;
    if (b[1] & 0x10) buttons |= JP_BUTTON_S1;  // Create
    if (b[1] & 0x20) buttons |= JP_BUTTON_S2;  // Options
    if (b[1] & 0x40) buttons |= JP_BUTTON_L3;
    if (b[1] & 0x80) buttons |= JP_BUTTON_R3;

    if (b[2] & 0x01) buttons |= JP_BUTTON_A1;  // PS
    if (b[2] & 0x02) buttons |= JP_BUTTON_A2;  // Touchpad click

    return buttons;
}

static inline void sony_access_set_input(input_event_t* event, const uint8_t sticks[4],
                                         uint8_t l2, uint8_t r2, uint32_t buttons)
{
    event->buttons = buttons;
    event->analog[ANALOG_LX] = sticks[0];
    event->analog[ANALOG_LY] = sticks[1];
    event->analog[ANALOG_RX] = sticks[2];
    event->analog[ANALOG_RY] = sticks[3];
    event->analog[ANALOG_L2] = l2;
    event->analog[ANALOG_R2] = r2;
}

// Full report body (USB 0x01, Bluetooth 0x31).
static inline bool sony_access_decode(input_event_t* event, const uint8_t* body, uint16_t len)
{
    if (len < SONY_ACCESS_BODY_MIN) return false;

    uint32_t buttons = sony_access_buttons(&body[SONY_ACCESS_BODY_BUTTONS]);
    if (body[SONY_ACCESS_BODY_BUTTONS + 2] & 0x04) buttons |= JP_BUTTON_A3;  // Mute
    sony_access_set_input(event, body, body[4], body[5], buttons);

    // Same encoding as the DualSense: level 0-10 low, charge state high.
    uint8_t level = body[SONY_ACCESS_BODY_BATTERY] & 0x0F;
    uint8_t state = body[SONY_ACCESS_BODY_BATTERY] >> 4;
    event->battery_charging = (state == 1);
    if (state == 2) {
        event->battery_level = 100;
    } else if (state <= 1) {
        event->battery_level = (level >= 10) ? 100 : level * 10 + 5;
    } else {
        event->battery_level = 0;  // Charge or temperature error
    }
    return true;
}

// Short Bluetooth report (0x01, 10 bytes with the ID), sent until the host asks
// for the full one: sticks, buttons, triggers. The bits above the touchpad click
// are a counter here, so there is no mute button to read.
static inline bool sony_access_decode_short(input_event_t* event, const uint8_t* body, uint16_t len)
{
    if (len < 9) return false;
    sony_access_set_input(event, body, body[7], body[8], sony_access_buttons(&body[4]));
    return true;
}

#endif // SONY_ACCESS_HEADER_H
