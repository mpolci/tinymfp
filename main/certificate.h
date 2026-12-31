#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define TLS_HOST "tinymfp.local"
typedef struct {
    char pem[3072];
    char key[768];
    uint8_t generated;
} identity_t;

typedef struct {
    char fingerprint[65], issuer[128], start[21], end[21];
    bool matches;
} certificate_info_t;

// The caller owns and clears all private buffers.
bool certificate_generate(identity_t *id,time_t now);
bool certificate_check(identity_t *id,certificate_info_t *info,time_t upload_time);
