#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// One bounded buffer per independently compressed plane.
typedef struct {
    uint8_t encoded[512*1024];
    size_t length;
    bool overflow;
} band_t;
bool band_encode(band_t *b, uint8_t *bitmap, unsigned width, unsigned height);
