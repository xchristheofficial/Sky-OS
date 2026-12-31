/* Sky Kernel — unified console (kernel/subsystems/terminal/).
 * One stream, two sinks: VGA text screen for the QEMU window and
 * COM1 serial for headless test harnesses. kprintf implements the
 * small format subset the shell needs (%s %d %u %x %c %%). */

#include "terminal.h"
#include "vga.h"
#include "serial.h"
#include "kstring.h"
#include <stdarg.h>

static int g_graphics = 0;
static int g_capture = 0;
static unsigned g_capture_len = 0;
static char g_capture_buf[16384];

void terminal_set_graphics(int on) { g_graphics = on ? 1 : 0; }
int terminal_graphics(void) { return g_graphics; }

void terminal_capture_begin(void) {
    g_capture = 1;
    g_capture_len = 0;
    g_capture_buf[0] = '\0';
}

const char *terminal_capture_end(void) {
    g_capture = 0;
    g_capture_buf[g_capture_len < sizeof(g_capture_buf) ? g_capture_len : sizeof(g_capture_buf) - 1] = '\0';
    return g_capture_buf;
}

void kputc(char c) {
    if (g_capture) {
        if ((c >= ' ' && c < 127) || c == '\n' || c == '\t' || c == '\r') {
            if (g_capture_len < sizeof(g_capture_buf) - 1) {
                g_capture_buf[g_capture_len++] = c;
                g_capture_buf[g_capture_len] = '\0';
            }
        }
    }
    if (!g_graphics) vga_putc(c);
    serial_putc(c);
}

void kprint(const char *s) {
    while (*s) kputc(*s++);
}

/* Print an unsigned value in `base`, honoring a minimum field width
 * (e.g. %02u -> "05", %4x -> "  2a"). Zero-padding goes after any sign. */
static void print_unsigned_padded(unsigned int v, unsigned base, int width, int zero_pad) {
    char buf[16];
    int i = 0;
    if (v == 0) buf[i++] = '0';
    while (v > 0) {
        unsigned digit = v % base;
        buf[i++] = (char)(digit < 10 ? ('0' + digit) : ('a' + digit - 10));
        v /= base;
    }
    int pad = width - i;
    if (!zero_pad) while (pad-- > 0) kputc(' ');
    else while (pad-- > 0) kputc('0');
    while (i > 0) kputc(buf[--i]);
}

static void print_i32_padded(int v, int width, int zero_pad) {
    if (v < 0) {
        kputc('-');
        /* Careful with INT_MIN: negate via unsigned magnitude. */
        unsigned int mag = (unsigned int)(-(v + 1)) + 1u;
        print_unsigned_padded(mag, 10, width - 1, zero_pad);
    } else {
        print_unsigned_padded((unsigned int)v, 10, width, zero_pad);
    }
}

void kprintf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') { kputc(*p); continue; }
        p++;
        if (*p == '\0') { kputc('%'); break; }
        /* Optional zero-pad flag + field width, e.g. %02u, %4d. */
        int zero_pad = 0;
        int width = 0;
        if (*p == '0') { zero_pad = 1; p++; }
        while (*p >= '0' && *p <= '9') { width = width * 10 + (*p - '0'); p++; }
        if (*p == '\0') { kputc('%'); break; }
        switch (*p) {
            case 's': {
                const char *s = va_arg(ap, const char *);
                kprint(s ? s : "(null)");
                break;
            }
            case 'c': kputc((char)va_arg(ap, int)); break;
            case 'd': case 'i': print_i32_padded(va_arg(ap, int), width, zero_pad); break;
            case 'u': print_unsigned_padded(va_arg(ap, unsigned int), 10, width, zero_pad); break;
            case 'x': print_unsigned_padded(va_arg(ap, unsigned int), 16, width, zero_pad); break;
            case '%': kputc('%'); break;
            default: kputc('%'); kputc(*p); break;
        }
    }
    va_end(ap);
}

void kclear(void) {
    vga_clear();
    serial_write("\033[2J\033[H"); /* ANSI clear for serial terminals */
}
