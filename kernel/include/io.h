/* Sky Kernel — low-level port I/O (x86 in/out instructions).
 * The whole driver layer talks to hardware through these primitives:
 * VGA cursor registers, the 16550 UART, the PS/2 controller, the PIT
 * timer, the CMOS RTC and the QEMU/Bochs power-management ports. */
#ifndef SKY_IO_H
#define SKY_IO_H

#include <stdint.h>

static inline void outb(uint16_t port, uint8_t value) {
    __asm__ volatile ("outb %0, %1" : : "a"(value), "Nd"(port));
}

static inline void outw(uint16_t port, uint16_t value) {
    __asm__ volatile ("outw %0, %1" : : "a"(value), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t value;
    __asm__ volatile ("inb %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline uint16_t inw(uint16_t port) {
    uint16_t value;
    __asm__ volatile ("inw %1, %0" : "=a"(value) : "Nd"(port));
    return value;
}

/* Small delay built from port-0x80 writes (POST-card style) — harmless
 * on QEMU and real hardware, long enough for slow devices to settle. */
static inline void io_wait(void) {
    outb(0x80, 0);
}

static inline void cli(void) {
    __asm__ volatile ("cli");
}

static inline void sti(void) {
    __asm__ volatile ("sti");
}

/* Halt the CPU until the next interrupt. In poll mode this is the idle
 * path the shell falls into between keystrokes. */
static inline void cpu_halt(void) {
    __asm__ volatile ("hlt");
}

#endif /* SKY_IO_H */
