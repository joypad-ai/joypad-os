// The real uart_device.c feeds the real uart_host.c through a fake wire.
#include <string.h>
#include "check.h"
#include "core/buttons.h"
#include "core/router/router.h"
#include "core/services/profiles/profile.h"
#include "hardware/gpio.h"
#include "hardware/irq.h"
#include "hardware/uart.h"
#include "native/device/uart/uart_device.h"
#include "native/host/uart/uart_host.h"
#include "pico/stdlib.h"

static uart_hw_t hw;
static uint8_t wire[65536];
static unsigned wire_head, wire_tail;
static bool to_host;            // the device also polls RX; it must see silence
static void (*rx_isr)(void);

unsigned uart_init(uart_inst_t* u, unsigned b) { return b; }
void uart_set_format(uart_inst_t* u, unsigned d, unsigned s, int p) {}
void uart_set_fifo_enabled(uart_inst_t* u, bool e) {}
void uart_set_irqs_enabled(uart_inst_t* u, bool r, bool t) {}
void uart_write_blocking(uart_inst_t* u, const uint8_t* b, size_t n) {
    memcpy(wire + wire_head, b, n); wire_head += n;
}
bool uart_is_readable(uart_inst_t* u) { return to_host && wire_tail < wire_head; }
char uart_getc(uart_inst_t* u) { return wire[wire_tail++]; }
uart_hw_t* uart_get_hw(uart_inst_t* u) { hw.dr = wire[wire_tail++]; return &hw; }
void gpio_set_function(unsigned p, int f) {}
void irq_set_exclusive_handler(int i, void (*h)(void)) { rx_isr = h; }
void irq_set_enabled(int i, bool e) {}
absolute_time_t get_absolute_time(void) { return 0; }
uint32_t to_ms_since_boot(absolute_time_t t) { return 0; }
output_target_t router_get_primary_output(void) { return OUTPUT_TARGET_UART; }
uint8_t router_get_player_count(output_target_t o) { return 0; }
uint8_t profile_get_active_index(output_target_t o) { return 0; }

// What the far side saw, per player
static struct { int x, y, events, presses; uint32_t buttons; uint8_t lx; } rx[8];
void router_submit_input(const input_event_t* e) {
    int p = e->dev_addr - 0xD0;
    rx[p].x += e->delta_x; rx[p].y += e->delta_y; rx[p].events++;
    if (e->buttons & ~rx[p].buttons) rx[p].presses++;
    rx[p].buttons = e->buttons; rx[p].lx = e->analog[ANALOG_LX];
}

static void pump(void) {
    uart_device_task();
    to_host = true;
    while (wire_tail < wire_head) {
        // Stay inside the host's 1024-byte ring
        unsigned end = wire_head;
        if (wire_head - wire_tail > 512) wire_head = wire_tail + 512;
        rx_isr(); uart_host_task();
        wire_head = end;
    }
    to_host = false; wire_head = wire_tail = 0;
}
static void reset(uart_device_mode_t mode) {
    uart_device_init(); uart_host_init(); uart_device_set_mode(mode);
    wire_head = wire_tail = 0; to_host = false;
    memset(rx, 0, sizeof(rx));
}
static void send(int player, int type, uint32_t buttons, int dx, int dy, int lx) {
    input_event_t e; init_input_event(&e);
    e.type = type; e.buttons = buttons; e.delta_x = dx; e.delta_y = dy;
    e.analog[ANALOG_LX] = lx;
    uart_device_queue_input(&e, player);
}
#define MOUSE(p, b, dx, dy) send(p, INPUT_TYPE_MOUSE, b, dx, dy, 128)
#define PAD(p, b, lx) send(p, INPUT_TYPE_GAMEPAD, b, 0, 0, lx)

int main(void) {
    char name[64];

    // Steady movement with no button change, every speed both ways
    for (int d = -300; d <= 300; d += 25) {
        reset(UART_DEVICE_MODE_ON_CHANGE);
        for (int i = 0; i < 20; i++) { MOUSE(0, 0, d, -d); pump(); }
        snprintf(name, sizeof name, "steady %d x", d); check(name, rx[0].x, 20 * d);
        snprintf(name, sizeof name, "steady %d y", d); check(name, rx[0].y, -20 * d);
    }

    // Range is also exact in stream mode
    reset(UART_DEVICE_MODE_STREAM);
    MOUSE(0, 0, 128, -129); pump();
    check("stream x", rx[0].x, 128); check("stream y", rx[0].y, -129);

    // Buttons survive a split, and are pressed once
    reset(UART_DEVICE_MODE_ON_CHANGE);
    MOUSE(0, JP_BUTTON_B1, 400, 0); pump();
    check("drag x", rx[0].x, 400);
    check("drag held", rx[0].buttons, JP_BUTTON_B1); check("drag presses", rx[0].presses, 1);
    MOUSE(0, 0, 0, 0); pump();
    check("release", rx[0].buttons, 0); check("release adds no movement", rx[0].x, 400);

    // Players keep separate movement
    reset(UART_DEVICE_MODE_ON_CHANGE);
    MOUSE(0, 0, 200, 0); MOUSE(1, 0, -200, 5); pump();
    check("p0 x", rx[0].x, 200); check("p1 x", rx[1].x, -200); check("p1 y", rx[1].y, 5);

    // Queue overflow: movement is late, not lost
    reset(UART_DEVICE_MODE_ON_CHANGE);
    for (int i = 0; i < 40; i++) MOUSE(0, 0, 10, 1);
    pump(); MOUSE(0, 0, 0, 0); pump();
    check("overflow x", rx[0].x, 400); check("overflow y", rx[0].y, 40);

    // Queue overflow: a dropped release goes out with the next report
    reset(UART_DEVICE_MODE_ON_CHANGE);
    PAD(1, JP_BUTTON_B1, 128); pump();
    for (int i = 0; i < 15; i++) PAD(0, 0, 100 + i);
    PAD(1, 0, 128); pump();
    PAD(1, 0, 128); pump();
    check("dropped release", rx[1].buttons, 0);

    // Unchanged pads and still mice stay quiet
    reset(UART_DEVICE_MODE_ON_CHANGE);
    for (int i = 0; i < 10; i++) { PAD(0, JP_BUTTON_B2, 90); MOUSE(1, 0, 0, 0); pump(); }
    check("pad sent once", rx[0].events, 1); check("still mouse sent once", rx[1].events, 1);
    check("pad stick", rx[0].lx, 90);

    return done("uart_mouse");
}
