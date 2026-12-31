#pragma once
#include <stdbool.h>
#include <stdint.h>

// After a successful join this is a LAN printer, even across a long AP
// outage. At first installation keep the original Wi-Fi setup fallback.
static inline bool retry_station(bool served,int64_t now,int64_t deadline)
{
    return served || now<deadline;
}

static inline unsigned retry_delay_ms(bool served,unsigned failures)
{
    if (!served || failures<3) return 1000;
    return failures<6?3000:10000;
}
