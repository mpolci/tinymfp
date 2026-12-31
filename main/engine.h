#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint32_t job,id;
    int code;
    const char *phase;
} engine_view_t;

// Only the USB host task manages the tracker. Readers get an immutable snapshot.
void engine_reset(void);
bool engine_due(int64_t now,unsigned sends,unsigned wakes,uint32_t job,bool sent);
void engine_result(const uint8_t *data,unsigned bytes,int64_t now,int64_t ready_at);
void engine_expire(int64_t now);
engine_view_t engine_view(void);
void engine_json(char *buf,size_t cap,uint32_t job);
