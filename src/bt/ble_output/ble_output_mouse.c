// ble_output_mouse.c - BLE Mouse Report Helpers
// SPDX-License-Identifier: Apache-2.0
// Copyright 2024 Robert Dale Smith
//
// Collects mouse events and turns them into BLE mouse HID reports.

#include "ble_output_mouse.h"
#include "core/buttons.h"

void ble_mouse_queue_reset(ble_mouse_queue_t *q)
{
    q->sent_x = q->total_x;
    q->sent_y = q->total_y;
    q->sent_wheel = q->total_wheel;
    q->buttons = 0;
    q->sent_buttons = 0;
}

void ble_mouse_queue_add(ble_mouse_queue_t *q, const input_event_t *event)
{
    if (!event || event->type != INPUT_TYPE_MOUSE) return;

    // Map JP_BUTTON_* to mouse buttons
    uint8_t buttons = 0;
    if (event->buttons & JP_BUTTON_B1) buttons |= (1 << 0);  // Left
    if (event->buttons & JP_BUTTON_B2) buttons |= (1 << 1);  // Right
    if (event->buttons & JP_BUTTON_B3) buttons |= (1 << 2);  // Middle
    if (event->buttons & JP_BUTTON_S1) buttons |= (1 << 3);  // Back
    if (event->buttons & JP_BUTTON_S2) buttons |= (1 << 4);  // Forward

    q->buttons = buttons;
    q->total_x += (uint32_t)(int32_t)event->delta_x;
    q->total_y += (uint32_t)(int32_t)event->delta_y;
    q->total_wheel += (uint32_t)(int32_t)event->delta_wheel;
}

bool ble_mouse_queue_pending(const ble_mouse_queue_t *q)
{
    return q->total_x != q->sent_x || q->total_y != q->sent_y ||
           q->total_wheel != q->sent_wheel || q->buttons != q->sent_buttons;
}

// Next step from sent towards total, limited to what a report field can carry.
static int8_t take_axis(uint32_t total, volatile uint32_t *sent)
{
    int32_t d = (int32_t)(total - *sent);
    if (d > 127) d = 127;
    if (d < -127) d = -127;
    *sent += (uint32_t)d;
    return (int8_t)d;
}

bool ble_mouse_queue_take(ble_mouse_queue_t *q, ble_mouse_report_t *report)
{
    if (!ble_mouse_queue_pending(q)) return false;

    report->buttons = q->buttons;
    q->sent_buttons = report->buttons;
    report->x = take_axis(q->total_x, &q->sent_x);
    report->y = take_axis(q->total_y, &q->sent_y);
    report->wheel = take_axis(q->total_wheel, &q->sent_wheel);
    return true;
}
