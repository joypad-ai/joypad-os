// Host test: usb2pce must pass on every mouse count, in the right direction.
// Runs the real pcengine_device.c and reads it the way the console does: four
// clock edges per scan, one nibble each (X high, X low, Y high, Y low).
//
// Build and run from this directory:
//   cc -std=gnu11 -Istubs -I../../src -I../../src/native/device/pcengine \
//      test_pce_mouse.c -o test_pce_mouse && ./test_pce_mouse
// Prints "ALL PASS" and exits 0 when every check holds.

#include <setjmp.h>
#include <stdio.h>
#include "native/device/pcengine/pcengine_device.c"

uint64_t fake_time_us;
int playersCount = 1;

static input_event_t queued;
static bool has_event;
const input_event_t* router_get_output(output_target_t o, uint8_t p)
{
    (void)o;
    if (p != 0 || !has_event) return NULL;
    has_event = false;
    return &queued;
}
const profile_t* profile_get_active(output_target_t o) { (void)o; return NULL; }
uint8_t profile_get_active_output_mode(output_target_t o) { (void)o; return BUTTON_MODE_2; }
void codes_task_for_output(output_target_t o) { (void)o; }
void profile_apply(const profile_t* p, uint32_t b, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry,
                   uint8_t l2, uint8_t r2, uint8_t rz, profile_output_t* out)
{
    (void)p; (void)rx; (void)ry; (void)l2; (void)r2; (void)rz;
    memset(out, 0, sizeof(*out));
    out->buttons = b;
    out->left_x = lx;
    out->left_y = ly;
}

static int edges, nibbles;
static uint8_t nibble[4];
static int words;
static jmp_buf out_of_edges;
uint32_t pio_sm_get_blocking(PIO p, uint sm)
{
    (void)p; (void)sm;
    if (edges-- == 0) longjmp(out_of_edges, 1);
    return 1;
}
void pio_sm_put(PIO p, uint sm, uint32_t word)
{
    (void)p; (void)sm;
    if (words++ & 1) nibble[nibbles++ & 3] = word & 0x0F;  // word 0, player 1
}

static int failures, checks;
static void check(const char* what, int size, int got, int want)
{
    checks++;
    if (got == want) return;
    if (failures++ < 12) printf("FAIL %s (%d): got %d want %d\n", what, size, got, want);
}

static void run_edges(int n)
{
    edges = n;
    if (!setjmp(out_of_edges)) core1_task();
}

static void move(int dx, int dy)
{
    memset(&queued, 0, sizeof(queued));
    queued.type = INPUT_TYPE_MOUSE;
    queued.analog[0] = queued.analog[1] = 128;
    queued.delta_x = dx;
    queued.delta_y = dy;
    has_event = true;
    pce_task();
}

static int sum_x, sum_y;
static void add_scan(void)
{
    // Left and up are positive on the wire.
    sum_x -= (int8_t)(nibble[0] << 4 | nibble[1]);
    sum_y -= (int8_t)(nibble[2] << 4 | nibble[3]);
    fake_time_us += 1000;  // idle past the 600 us scan timeout
    pce_task();
}
static void scan(void) { nibbles = 0; run_edges(4); add_scan(); }

static void start(void)
{
    memset(&pce_state, 0, sizeof(pce_state));
    state = 3;
    output_exclude = false;
    sum_x = sum_y = 0;
    has_event = false;
    fake_time_us += 1000;
}

int main(void)
{
    // The same distance arrives whatever the speed, and equally both ways.
    for (int size = 1; size <= 127; size++)
        for (int dir = -1; dir <= 1; dir += 2) {
            start();
            for (int i = 0; i < 400; i++) { move(dir * size, -dir * size); scan(); }
            check("x, one report per scan", dir * size, sum_x, dir * (size * 400 / 4));
            check("y, one report per scan", dir * size, sum_y, -dir * (size * 400 / 4));
        }

    // Several reports between two scans add up. Past what a byte can carry the
    // movement is limited to full speed; it must not turn around.
    for (int reports = 1; reports <= 40; reports++) {
        int want = reports * 100 / 4;
        start();
        for (int i = 0; i < reports; i++) move(100, -100);
        scan();
        check("x, fast swipe", reports, sum_x, want > 127 ? 127 : want);
        check("y, fast swipe", reports, sum_y, want > 127 ? -127 : -want);
    }

    // A game that does not read the pad for a while gets no backlog.
    start();
    for (int i = 0; i < 5000; i++) move(100, 0);
    for (int i = 0; i < 10; i++) scan();
    check("x, after a long time without scans", 0, sum_x, 127);

    // Movement that arrives halfway through a scan goes out with the next one,
    // even if the mouse has stopped, and does not disturb the scan under way.
    start();
    move(40, 0);
    nibbles = 0;
    run_edges(2);
    move(80, 0);
    run_edges(2);
    add_scan();
    check("x, scan under way", 0, sum_x, 10);
    scan();
    check("x, scan after it", 0, sum_x, 30);
    scan();
    check("x, nothing sent twice", 0, sum_x, 30);

    printf(failures ? "%d of %d FAILED\n" : "ALL PASS (%2$d checks)\n", failures, checks);
    return failures != 0;
}
