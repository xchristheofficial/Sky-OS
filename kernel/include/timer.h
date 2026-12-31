/* Sky Kernel — PIT timer (8254 channel 0) + uptime accounting.
 * Programmed at 1000 Hz (divisor 1193). In poll mode the shell calls
 * timer_poll() every loop iteration so uptime stays accurate without
 * needing interrupts yet (the IDT lands in kernel/core/interrupts/). */
#ifndef SKY_TIMER_H
#define SKY_TIMER_H

#include <stdint.h>

void timer_init(void);
void timer_poll(void);
uint32_t timer_uptime_ms(void);
uint32_t timer_uptime_s(void);

/* Busy-wait for `ms` milliseconds using the PIT (boot-time delays). */
void timer_sleep_ms(uint32_t ms);

#endif /* SKY_TIMER_H */
