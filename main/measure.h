#pragma once
#include <stdint.h>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
static inline uint64_t micros(void) { return esp_timer_get_time(); }
#else
#include <time.h>
static inline uint64_t micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000+t.tv_nsec/1000;
}
#endif
