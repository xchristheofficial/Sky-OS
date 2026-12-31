/* Sky Kernel — PS/2 mouse driver (polled, 3-byte packets).
 *
 * The controller multiplexes keyboard and mouse bytes on port 0x60;
 * status port 0x64 bit 5 marks mouse bytes, which is how this
 * driver and keyboard.c coexist without eating each other's input.
 * Init enables the aux device and turns on data reporting; poll
 * assembles packets (sync bit 3 of byte 0) into absolute screen
 * coordinates with sign-extended deltas, clamped to the display. */

#include "mouse.h"
#include "io.h"

#define PS2_DATA    0x60
#define PS2_STATUS  0x64
#define PS2_CMD_AUX_ENABLE 0xA8
#define PS2_CMD_WRITE_MOUSE 0xD4

#define MOUSE_SET_DEFAULTS 0xF6
#define MOUSE_ENABLE       0xF4
#define MOUSE_ACK          0xFA

#define POLL_LIMIT 100000u

static int g_screen_w = 1024;
static int g_screen_h = 768;
static int g_x = 512;
static int g_y = 384;
static int g_buttons = 0;

/* Packet assembly state. */
static int g_phase = 0;
static int g_sign_x = 0;
static int g_sign_y = 0;
static int g_dx = 0;

static int wait_status_bit(uint8_t mask, int want) {
    for (uint32_t i = 0; i < POLL_LIMIT; i++) {
        if ((inb(PS2_STATUS) & mask) != 0) {
            if (want) return 1;
        } else if (!want) {
            return 1;
        }
    }
    return 0;
}

static void ps2_write_byte(uint8_t byte) {
    if (!wait_status_bit(0x02, 0)) return;  /* input buffer full: give up */
    outb(PS2_DATA, byte);
}

static int mouse_send(uint8_t byte) {
    if (!wait_status_bit(0x02, 0)) return 0;
    outb(PS2_STATUS, PS2_CMD_WRITE_MOUSE);
    ps2_write_byte(byte);
    if (!wait_status_bit(0x01, 1)) return 0;
    return inb(PS2_DATA) == MOUSE_ACK;
}

void mouse_init(int screen_w, int screen_h) {
    if (screen_w > 0) g_screen_w = screen_w;
    if (screen_h > 0) g_screen_h = screen_h;
    g_x = g_screen_w / 2;
    g_y = g_screen_h / 2;
    g_buttons = 0;
    g_phase = 0;

    outb(PS2_STATUS, PS2_CMD_AUX_ENABLE);
    /* Drain anything stale so the first packet starts aligned. */
    while (inb(PS2_STATUS) & 0x01) { (void)inb(PS2_DATA); }

    (void)mouse_send(MOUSE_SET_DEFAULTS);
    (void)mouse_send(MOUSE_ENABLE);
}

static int clampi(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void mouse_poll(void) {
    for (int guard = 0; guard < 64; guard++) {
        uint8_t st = inb(PS2_STATUS);
        if (!(st & 0x01)) break;          /* nothing waiting */
        if (!(st & 0x20)) break;          /* front byte belongs to keyboard */
        uint8_t b = inb(PS2_DATA);
        switch (g_phase) {
            case 0:
                if (!(b & 0x08)) {        /* not a sync byte: drop it   */
                    g_phase = 0;
                    break;
                }
                g_buttons = b & 0x07;
                g_sign_x = (b & 0x10) ? 1 : 0;
                g_sign_y = (b & 0x20) ? 1 : 0;
                g_phase = 1;
                break;
            case 1:
                g_dx = (int)b;
                if (g_sign_x) g_dx -= 256;
                g_phase = 2;
                break;
            default: {                    /* case 2: Y moves up-positive */
                int dy = (int)b;
                if (g_sign_y) dy -= 256;
                g_x = clampi(g_x + g_dx, 0, g_screen_w - 1);
                g_y = clampi(g_y - dy, 0, g_screen_h - 1);
                g_phase = 0;
                break;
            }
        }
    }
}

void mouse_get_state(int *x, int *y, int *buttons) {
    if (x) *x = g_x;
    if (y) *y = g_y;
    if (buttons) *buttons = g_buttons;
}
