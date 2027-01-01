/* Sky Kernel — PS/2 keyboard driver (scancode set 1, US layout).
 * Polls controller status port 0x64: bit0 = output buffer full.
 * Key-release codes have bit 7 set and are swallowed (release state
 * for shift is tracked so upper-case works). Extended keys (0xE0
 * prefix) are consumed so arrows don't inject garbage into the shell. */

#include "keyboard.h"
#include "io.h"

#define KB_DATA   0x60
#define KB_STATUS 0x64
#define RELEASE   0x80

static int g_shift = 0;
static int g_caps = 0;
static int g_ctrl = 0;
static int g_extended = 0;

/* Index = scancode (make code). 0 = unmapped/special. */
static const char scancode_map[128] = {
    0,   27,  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', 8,   '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0,   'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0,   '\\','z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   '+', 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};
static const char scancode_map_shift[128] = {
    0,   27,  '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', 8,   '\t',
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0,   'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0,   '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0,   '*', 0,   ' ', 0,   0,   0,   0,   0,   0,
    0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
    0,   0,   0,   '+', 0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,   0,
};

void keyboard_init(void) {
    /* The controller is already initialised by SeaBIOS; we only
     * reset our translation state. (A full PS/2 init sequence —
     * self-test, dual-device probe — lands with the interrupt
     * driver in kernel/core/interrupts/.) */
    g_shift = 0;
    g_caps = 0;
    g_ctrl = 0;
    g_extended = 0;
}

int keyboard_getc(void) {
    uint8_t st = inb(KB_STATUS);
    if ((st & 0x01) == 0) return 0; /* nothing waiting */
    if (st & 0x20) return 0;        /* front byte is MOUSE data - leave it
                                     * for mouse_poll() (PS/2 bit5) */
    uint8_t sc = inb(KB_DATA);

    if (sc == 0xE0) { g_extended = 1; return 0; }        /* ext prefix */
    if (g_extended) {
        g_extended = 0;
        if (sc & 0x80) return 0;                          /* ext key release */
        switch (sc) {
            case 0x48: return KEY_UP;
            case 0x50: return KEY_DOWN;
            case 0x4B: return KEY_LEFT;
            case 0x4D: return KEY_RIGHT;
            default: return 0;                            /* swallow other ext keys */
        }
    }

    int released = (sc & RELEASE) != 0;
    uint8_t code = sc & 0x7F;

    if (code == 0x2A || code == 0x36) {                  /* L/R shift */
        g_shift = released ? 0 : 1;
        return 0;
    }
    if (code == 0x1D) {                  /* L/Ctrl */
        g_ctrl = released ? 0 : 1;
        return 0;
    }
    if (released) return 0;                              /* ignore key-up */
    if (code == 0x3A) { g_caps = !g_caps; return 0; }    /* caps lock */

    char c = g_shift ? scancode_map_shift[code] : scancode_map[code];
    if (g_caps && c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    else if (g_caps && g_shift && c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');

    if (code == 0x01) return KEY_ESC;
    if (code == 0x0E) return KEY_BACKSPACE;
    if (code == 0x1C) return KEY_ENTER;
    if (g_ctrl) {
        char b = scancode_map[code];
        if (b == 'c') return KEY_CTRL_C;
        if (b == 'v') return KEY_CTRL_V;
        if (b == 'x') return KEY_CTRL_X;
        if (b == 'f') return KEY_CTRL_F;
        if (b == 'z') return KEY_CTRL_Z;
        if (b == 'y') return KEY_CTRL_Y;
        return 0;
    }
    return (unsigned char)c;
}

char keyboard_getchar(void) {
    for (;;) {
        int c = keyboard_getc();
        if (c == KEY_ENTER) return '\n';
        if (c == KEY_BACKSPACE) return '\b';
        if (c > 0) return (char)c;
    }
}
