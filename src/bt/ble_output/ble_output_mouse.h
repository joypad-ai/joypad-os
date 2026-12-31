// ble_output_mouse.h - BLE Mouse Report Helpers
// SPDX-License-Identifier: Apache-2.0
// Copyright 2024 Robert Dale Smith

#ifndef BLE_OUTPUT_MOUSE_H
#define BLE_OUTPUT_MOUSE_H

#include "core/input_event.h"
#include <stdbool.h>
#include <stdint.h>

// 4-byte mouse report (buttons + X + Y + wheel)
typedef struct __attribute__((packed)) {
    uint8_t buttons;    // Button states (5 buttons)
    int8_t x;           // X movement (-127 to 127)
    int8_t y;           // Y movement (-127 to 127)
    int8_t wheel;       // Vertical scroll (-127 to 127)
} ble_mouse_report_t;

// Mouse state waiting to be sent. Movement is kept as running totals: the app
// loop only writes the totals and the BTstack side only writes what it has sent,
// so the two threads on nRF/ESP32 never update the same counter.
typedef struct {
    volatile uint32_t total_x, total_y, total_wheel;
    volatile uint8_t buttons;
    volatile uint32_t sent_x, sent_y, sent_wheel;
    volatile uint8_t sent_buttons;
} ble_mouse_queue_t;

// Forget unsent movement and treat all buttons as released (link down / init).
void ble_mouse_queue_reset(ble_mouse_queue_t *q);

// Add a mouse event's movement and record its button state.
void ble_mouse_queue_add(ble_mouse_queue_t *q, const input_event_t *event);

// True while there is movement or a button change the host has not been sent.
bool ble_mouse_queue_pending(const ble_mouse_queue_t *q);

// Fill the next report, up to 127 counts per axis; the rest stays queued.
// Returns false if there was nothing to send.
bool ble_mouse_queue_take(ble_mouse_queue_t *q, ble_mouse_report_t *report);

#endif // BLE_OUTPUT_MOUSE_H
