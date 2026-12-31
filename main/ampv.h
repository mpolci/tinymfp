#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

enum { AMPV_MAX=65536 };
typedef struct ampv_reply {
    unsigned length,mono,color;
    const char *result;
} ampv_reply_t;
bool ampv_command(uint8_t dst[16],unsigned step);
unsigned ampv_length(const uint8_t header[16]);
bool ampv_parse(ampv_reply_t *r,const uint8_t *p,size_t n);
