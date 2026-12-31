/* Sky Kernel — 16550 UART (COM1) driver.
 *   base 0x3F8 · DLAB divisor latch · 38400 baud · 8 data bits,
 *   no parity, 1 stop bit · FIFO enabled · DTR+RTS asserted.
 * QEMU maps this to -serial stdio / a file / a socket, which is
 * what makes headless boot tests (qemu/test-boot.sh) possible:
 * the test pipes keystrokes in and greps the banner + shell
 * replies out of the captured serial log. */

#include "serial.h"
#include "io.h"

#define COM1 0x3F8
#define REG_DATA        (COM1 + 0)  /* RBR (read) / THR (write) */
#define REG_IER         (COM1 + 1)  /* interrupt enable / DLAB divisor hi */
#define REG_IIR         (COM1 + 2)  /* interrupt identification (read) */
#define REG_FCR         (COM1 + 2)  /* FIFO control (write) */
#define REG_LCR         (COM1 + 3)  /* line control */
#define REG_MCR         (COM1 + 4)  /* modem control */
#define REG_LSR         (COM1 + 5)  /* line status */
#define LSR_DATA_READY  0x01
#define LSR_THR_EMPTY   0x20

void serial_init(void) {
    outb(REG_IER, 0x00);            /* disable UART interrupts (polling) */
    outb(REG_LCR, 0x80);            /* DLAB on: set baud divisor next */
    outb(REG_DATA, 0x03);           /* divisor low  -> 38400 baud */
    outb(REG_IER, 0x00);            /* divisor high */
    outb(REG_LCR, 0x03);            /* DLAB off: 8 bits, no parity, 1 stop */
    outb(REG_FCR, 0xC7);            /* FIFO on, clear RX/TX, 14-byte trigger */
    outb(REG_MCR, 0x0B);            /* DTR + RTS + OUT2 */
}

void serial_putc(char c) {
    if (c == '\n') serial_putc('\r'); /* terminals expect CRLF */
    while ((inb(REG_LSR) & LSR_THR_EMPTY) == 0) { /* spin until ready */ }
    outb(REG_DATA, (uint8_t)c);
}

void serial_write(const char *s) {
    while (*s) serial_putc(*s++);
}

int serial_available(void) {
    return (inb(REG_LSR) & LSR_DATA_READY) != 0;
}

int serial_getc(void) {
    if (!serial_available()) return -1;
    return inb(REG_DATA);
}
