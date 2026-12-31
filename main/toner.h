#pragma once
#include "ui_language.h"
#include <stddef.h>
#include <stdint.h>

// The same eight bytes describe the engine and the four supply estimates.
enum { TONER_CAPACITY=255, TONER_TRANSFER=8+256 };
typedef struct {
    uint32_t value,mask;
    const char *name,*label,*italian,*code;
    unsigned level;
    bool verified,show_toner;
} samsung_status_t;

static inline const char *samsung_label(const samsung_status_t *s)
{
    return UI(s->label, s->italian);
}

typedef struct {
    const char *state;
    const samsung_status_t *samsung;
    int64_t measured_us;
    unsigned bytes, sends;
    uint8_t raw[8];  // status followed by K,C,M,Y
    bool valid, busy;
} toner_view_t;

toner_view_t toner_view(void);
bool toner_request(void);
void toner_refresh(void);
const samsung_status_t *samsung_decode(const uint8_t prefix[4]);
// The following functions run only on the USB host task.
bool toner_queued(void);
bool toner_background(void);
void toner_expire(void);
void toner_disconnect(void);
void toner_complete(const char *error,const uint8_t *data,unsigned bytes);
