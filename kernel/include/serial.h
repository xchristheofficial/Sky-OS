/* Sky Kernel — 16550 UART driver for COM1 (I/O port 0x3F8).
 * The serial port is Sky OS's headless lifeline: with QEMU's
 * `-serial stdio` (or `-nographic`) the entire boot + Sky Shell
 * session is visible and scriptable over a terminal — which is
 * exactly how `qemu/test-boot.sh` drives and asserts the kernel. */
#ifndef SKY_SERIAL_H
#define SKY_SERIAL_H

void serial_init(void);
void serial_putc(char c);
void serial_write(const char *s);
/* Non-blocking receive: returns a byte (0-255) or -1 if none arrived. */
int serial_getc(void);
int serial_available(void);

#endif /* SKY_SERIAL_H */
