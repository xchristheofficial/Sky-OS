/* Sky Kernel — PIT channel-0 timer at 1000 Hz.
 * Divisor = 1193182 / 1000 = 1193. Polling accounting: each
 * timer_poll() latches the down-counter; when the new reading is
 * GREATER than the previous one the counter wrapped, and we add
 * the elapsed counts to the millisecond total. Accurate as long
 * as poll() runs at least every ~1.19 s (the shell polls per loop). */

#include "timer.h"
#include "io.h"

#define PIT_CH0   0x40
#define PIT_CMD   0x43
#define PIT_HZ    1000u
#define PIT_FREQ  1193182u
#define DIVISOR   (PIT_FREQ / PIT_HZ)

static uint32_t g_ms = 0;
/* Fractional remainder (counts*1000 mod PIT_FREQ) carried between polls:
 * without it, polls more frequent than 1 kHz truncate to 0 ms forever
 * and uptime/sleep never advance. (Found by the QEMU boot test.) */
static uint32_t g_frac = 0;
static uint16_t g_last = 0;
static int g_started = 0;

void timer_init(void) {
    uint16_t divisor = (uint16_t)DIVISOR;
    outb(PIT_CMD, 0x36);                    /* ch0, lo+hi, rate generator */
    outb(PIT_CH0, (uint8_t)(divisor & 0xFF));
    outb(PIT_CH0, (uint8_t)((divisor >> 8) & 0xFF));
    g_ms = 0;
    g_frac = 0;
    g_last = divisor;
    g_started = 1;
}

static uint16_t pit_read_counter(void) {
    outb(PIT_CMD, 0x00);                    /* latch channel 0 */
    uint8_t lo = inb(PIT_CH0);
    uint8_t hi = inb(PIT_CH0);
    return (uint16_t)(lo | (hi << 8));
}

void timer_poll(void) {
    if (!g_started) return;
    uint16_t now = pit_read_counter();
    uint32_t elapsed_counts;
    if (now > g_last) {
        /* Counter wrapped: counts from g_last down to 0 and back to now. */
        elapsed_counts = (uint32_t)g_last + ((uint32_t)DIVISOR - now);
    } else {
        elapsed_counts = (uint32_t)(g_last - now);
    }
    uint32_t scaled = elapsed_counts * 1000u + g_frac;
    g_ms += scaled / PIT_FREQ;
    g_frac = scaled % PIT_FREQ;
    g_last = now;
}

uint32_t timer_uptime_ms(void) {
    timer_poll();
    return g_ms;
}

uint32_t timer_uptime_s(void) {
    return timer_uptime_ms() / 1000u;
}

void timer_sleep_ms(uint32_t ms) {
    uint32_t start = timer_uptime_ms();
    while ((uint32_t)(timer_uptime_ms() - start) < ms) {
        __asm__ volatile ("pause");
    }
}
