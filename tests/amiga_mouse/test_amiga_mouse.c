// Host test: usb2ami must not lose mouse movement smaller than the DPI divider.
// Runs the real amiga_device.c and counts the quadrature steps it puts out.
//
// Build and run from this directory:
//   cc -std=gnu11 -Istubs -I../../src -I../../src/native/device/amiga \
//      test_amiga_mouse.c -o test_amiga_mouse && ./test_amiga_mouse
// Prints "ALL PASS" and exits 0 when every check holds.

#include <stdio.h>
static int quiet(const char* f, ...) { (void)f; return 0; }
#define printf quiet
#include "native/device/amiga/amiga_device.c"
#undef printf

uint64_t fake_time_us;
static flash_t settings;
flash_t* flash_get_settings(void) { return &settings; }
void flash_save(const flash_t* s) { (void)s; }
void leds_set_color(uint8_t r, uint8_t g, uint8_t b) { (void)r; (void)g; (void)b; }
void router_set_tap(output_target_t o, router_tap_callback_t cb) { (void)o; (void)cb; }

static int failures, checks;
static void check(const char* what, int got, int want)
{
    checks++;
    if (got == want) return;
    failures++;
    fprintf(stdout, "FAIL %s: got %d want %d\n", what, got, want);
}

static int steps_x, steps_y;

// The driver counts its phase down for positive movement.
static int phase_step(uint8_t before, uint8_t after)
{
    int d = (before - after) & 3;
    return d == 3 ? -1 : d;
}

static void drain(void)
{
    do {
        uint8_t x = quad_x, y = quad_y;
        amiga_device_task();
        steps_x += phase_step(x, quad_x);
        steps_y += phase_step(y, quad_y);
    } while (mouse_accum_x || mouse_accum_y);
}

static void unplug(void)
{
    input_event_t e;
    memset(&e, 0, sizeof(e));
    e.type = INPUT_TYPE_NONE;
    amiga_tap_callback(OUTPUT_TARGET_AMIGA, 0, &e);
}

static void move(int dx, int dy, int reports)
{
    input_event_t e;
    memset(&e, 0, sizeof(e));
    e.type = INPUT_TYPE_MOUSE;
    e.delta_x = dx;
    e.delta_y = dy;
    while (reports--) {
        amiga_tap_callback(OUTPUT_TARGET_AMIGA, 0, &e);
        drain();
    }
}

static void start(int platform, int divider)
{
    unplug();
    current_platform = (amiga_platform_t)platform;
    dpi[platform] = divider;
    steps_x = steps_y = 0;
}

int main(void)
{
    // The same distance gives the same steps however it is split into reports.
    for (int p = 0; p < AMIGA_PLATFORM_COUNT; p++)
        for (int d = DPI_MIN; d <= DPI_MAX; d++)
            for (int size = 1; size <= 12; size++) {
                start(p, d);
                move(size, -size, 840 / size);
                check("steps x", steps_x, 840 / size * size / d);
                check("steps y", steps_y, -(840 / size * size / d));
            }

    // Moving out and back slowly ends where it started.
    start(AMIGA_PLATFORM_AMIGA, 3);
    move(1, -1, 100);
    move(-1, 1, 100);
    check("round trip x", steps_x, 0);
    check("round trip y", steps_y, 0);

    // A fast report with the largest delta doesn't overflow the carry.
    start(AMIGA_PLATFORM_AMIGA, 8);
    move(7, -7, 1);
    move(32767, -32767, 1);
    check("large delta x", steps_x, (32767 + 7) / 8);
    check("large delta y", steps_y, -((32767 + 7) / 8));

    // Unplugging drops the leftover, so the next mouse starts clean.
    start(AMIGA_PLATFORM_AMIGA, 2);
    move(1, 1, 1);
    unplug();
    move(1, 1, 1);
    check("unplug clears x", steps_x, 0);
    check("unplug clears y", steps_y, 0);

    fprintf(stdout, "%d checks, %d failed\n%s\n", checks, failures, failures ? "FAILED" : "ALL PASS");
    return failures != 0;
}
