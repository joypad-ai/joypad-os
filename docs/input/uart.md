# UART Input Interface

Receives controller inputs from a remote device over UART serial and submits them to the router. This enables external microcontrollers -- an ESP32 Bluetooth bridge, another Joypad board, or an AI platform -- to inject controller data into the Joypad OS pipeline.

## Protocol

- **Bus**: UART serial, 8N1. The driver default is 1,000,000 baud; the apps below use 115200
- **Method**: Packet-based protocol (`src/core/uart/uart_protocol.h`) with CRC-8 validation. See [UART Output](../output/uart.md) for the packet format
- **Polling**: `uart_host_task()` called from main loop, processes RX data that an interrupt collects in a 1024-byte buffer
- **Location**: `src/native/host/uart/`

## Operating Modes

| Mode | Description |
|------|-------------|
| `UART_HOST_MODE_OFF` | UART host disabled |
| `UART_HOST_MODE_NORMAL` | Submit UART inputs to router (like USB or native inputs) |

UART inputs are routed like any other controller: each remote player gets its own device address, and the app's merge mode decides how it combines with local controllers.

## Use Cases

- **Synthetic input**: joypad-mcp or another program drives the adapter as a controller, through a USB-serial bridge
- **External microcontroller**: any MCU that speaks the packet protocol can send controller data

## Configuration

Default UART pins (overridable per-app):

| Pin | Default GPIO | Function |
|-----|-------------|----------|
| UART_HOST_TX_PIN | 4 | TX (to remote RX) |
| UART_HOST_RX_PIN | 5 | RX (from remote TX) |

Custom pin initialization via `uart_host_init_pins(tx, rx, baud)`.

- **Peripheral**: `uart1` by default
- **Max players**: 8 simultaneous via UART
- **Device address range**: 0xD0-0xD7 (player index 0-7)

## Connection Detection

`uart_host_is_connected()` returns true when a valid packet arrived in the last 5 seconds. Statistics are available via `uart_host_get_rx_count()`, `uart_host_get_error_count()`, and `uart_host_get_crc_errors()`.

## Feedback

`uart_host` only receives. It sends no rumble or LED feedback and does not answer `PING`. Callbacks can be registered for profile change and output mode change requests from the remote, but no app registers them yet, and connect/disconnect packets are only logged.

## Apps Using This Input

These builds read UART input on GPIO 0 (TX) and GPIO 1 (RX) at 115200 baud. The TX pin also carries the debug log.

| App | Build Command |
|-----|---------------|
| `usb2usb` | `make usb2usb_feather_rp2040_usb_host` |
| `usb2usb` | `make usb2usb_feather_rp2040_usb_host_max3421` |
| `universal` | `make universal_feather_rp2040_usb_host` |
