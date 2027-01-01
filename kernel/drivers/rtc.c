/* Sky Kernel — CMOS RTC reader (MC146818).
 * Reads registers through the index/data ports, handling BCD mode
 * and the update-in-progress bit (wait for a stable snapshot so
 * seconds/minutes can't tear across a one-second boundary). */

#include "rtc.h"
#include "io.h"

#define CMOS_ADDR 0x70
#define CMOS_DATA 0x71

#define REG_SEC   0x00
#define REG_MIN   0x02
#define REG_HOUR  0x04
#define REG_DAY   0x07
#define REG_MONTH 0x08
#define REG_YEAR  0x09
#define REG_STATUS_B 0x0B
#define REG_STATUS_A 0x0A

static uint8_t cmos_read(uint8_t reg) {
    outb(CMOS_ADDR, reg);
    io_wait();
    return inb(CMOS_DATA);
}

static uint8_t bcd_to_bin(uint8_t v) {
    return (uint8_t)((v & 0x0F) + ((v >> 4) * 10));
}

void rtc_now(sky_time_t *out) {
    /* Wait until "update in progress" clears, then snapshot. The
     * spin is bounded: a stuck UIP bit (emulator quirk, dead RTC)
     * must degrade to a possibly-torn read, never a hung boot. */
    for (uint32_t spin = 0; spin < 1000000u; spin++) {
        if ((cmos_read(REG_STATUS_A) & 0x80) == 0) break;
    }

    uint8_t sec   = cmos_read(REG_SEC);
    uint8_t min   = cmos_read(REG_MIN);
    uint8_t hour  = cmos_read(REG_HOUR);
    uint8_t day   = cmos_read(REG_DAY);
    uint8_t month = cmos_read(REG_MONTH);
    uint8_t year  = cmos_read(REG_YEAR);
    uint8_t mode  = cmos_read(REG_STATUS_B);

    int binary_mode = (mode & 0x04) != 0;
    int hours_24 = (mode & 0x02) != 0;

    if (!binary_mode) {
        sec = bcd_to_bin(sec); min = bcd_to_bin(min);
        day = bcd_to_bin(day); month = bcd_to_bin(month);
        year = bcd_to_bin(year);
        if (!hours_24) {
            uint8_t pm = (hour & 0x80) != 0;
            hour = bcd_to_bin((uint8_t)(hour & 0x7F));
            if (pm && hour < 12) hour = (uint8_t)(hour + 12);
            if (!pm && hour == 12) hour = 0;
        } else {
            hour = bcd_to_bin(hour);
        }
    } else if (!hours_24) {
        uint8_t pm = (hour & 0x80) != 0;
        hour = (uint8_t)(hour & 0x7F);
        if (pm && hour < 12) hour = (uint8_t)(hour + 12);
        if (!pm && hour == 12) hour = 0;
    }

    out->second = sec;
    out->minute = min;
    out->hour = hour;
    out->day = day;
    out->month = month;
    out->year = (uint16_t)(year >= 70 ? 1900 + year : 2000 + year);
}
