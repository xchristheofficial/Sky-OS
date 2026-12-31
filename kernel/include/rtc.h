/* Sky Kernel — MC146818 CMOS real-time clock (ports 0x70/0x71).
 * Lets the native Sky Shell answer `date`/`time` with the host clock
 * QEMU hands the guest as its wall-clock starting point. */
#ifndef SKY_RTC_H
#define SKY_RTC_H

#include <stdint.h>

typedef struct {
    uint8_t second, minute, hour;
    uint8_t day, month;
    uint16_t year;
} sky_time_t;

void rtc_now(sky_time_t *out);

#endif /* SKY_RTC_H */
