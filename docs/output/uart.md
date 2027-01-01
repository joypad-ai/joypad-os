# UART Output Interface

Sends controller input events over UART serial to an external microcontroller. Designed for bridging USB/BT controller inputs to devices like ESP32-S3 (for AI processing), another Joypad board, or any external MCU that needs controller state.

## Protocol

- **Wire protocol**: UART serial with framed binary packets
- **PIO programs**: None (uses hardware UART peripheral)
- **Core**: Runs on Core 0 (not timing-critical)
- **Default baud rate**: 1,000,000 (8N1)
- **Packet format**: `[0xAA][length][type][payload][CRC-8]`, payload up to 64 bytes, multi-byte values little-endian (defined in `core/uart/uart_protocol.h`)

The link is bidirectional: controller events go out, feedback commands (rumble, LEDs) come in. `uart_device` handles both directions itself. Do not start [`uart_host`](../input/uart.md) on the same UART peripheral: whichever initializes second resets the other's setup, and both read the same received bytes.

### GPIO Pins

| Signal | GPIO | Notes |
|--------|------|-------|
| TX | GP4 | Default (Qwiic cable SDA position) |
| RX | GP5 | Default (Qwiic cable SCL position) |

Pins are configurable at init time via `uart_device_init_pins()`. Connect TX to the other side's RX. A standard Qwiic cable is wired straight through, so two boards with the same pin assignment need TX and RX swapped.

## Player Support

- **Max players**: 8 (each event carries its player index, 0-7)

## Operating Modes

| Mode | Constant | Description |
|------|----------|-------------|
| Off | `UART_DEVICE_MODE_OFF` | UART device disabled |
| Stream | `UART_DEVICE_MODE_STREAM` | Send all input events continuously |
| On Change | `UART_DEVICE_MODE_ON_CHANGE` | Only send when state changes |
| On Request | `UART_DEVICE_MODE_ON_REQUEST` | Only send when remote requests |

On Change is the default. On Request is not implemented yet: no packet type asks for an input event, and the mode currently sends every event, like Stream.

## Button Mapping

Input events are sent as a compact 14-byte `uart_input_event_t`: player index, device type, buttons, six analog axes and mouse X/Y movement. Motion, touchpad, keyboard keys and battery level are not sent. Buttons are active-high (1 = pressed). No console-specific button translation is performed -- the remote device receives `JP_BUTTON_*` constants directly and performs its own mapping.

## Analog Mapping

Six axes are transmitted as-is: LX, LY, RX, RY (0-255, 128 = center), then L2 and R2 (0-255, 0 = released).

## Feedback

The UART device supports bidirectional feedback from the remote MCU:

- **Rumble**: Remote can send rumble commands (player index, left/right motor intensity, duration). `usb2uart` ignores the duration, so send a zero-intensity command to stop. Delivered via registered callback (`uart_device_set_rumble_callback`).
- **LED**: Remote can send LED commands (player index, pattern, RGB color). Delivered via registered callback (`uart_device_set_led_callback`).

### Connection Events

The API can send player connect/disconnect notifications, but no app calls it yet:

- `uart_device_send_connect()` -- player connected with device type, VID/PID
- `uart_device_send_disconnect()` -- player disconnected

## Diagnostics

Statistics available via API:
- TX/RX packet counts
- Error count
- Queue drop count (events dropped when TX queue full)
- Connection status (true if a valid packet arrived in the last 5 seconds)

## Profiles

No profiles. Button mapping is passed through unchanged.

## Apps Using This Output

| App | Description |
|-----|-------------|
| `usb2uart` | USB controllers to UART serial bridge |
