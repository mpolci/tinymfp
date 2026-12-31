#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "device_status.h"

// Versioned byte layout for NVS and the administration form.
typedef struct {
    uint8_t version,automatic,normal,dim,off_minutes;
} preferences_t;
_Static_assert(sizeof(preferences_t)==5,"Unexpected preference layout");
#define DEFAULT_PREFERENCES {1,0,40,7,5}

static inline bool preferences_valid(preferences_t p)
{
    return p.version==1 && p.automatic<=1 && p.normal>=1 && p.normal<=100 &&
           p.dim>=1 && p.dim<=p.normal &&
           (p.off_minutes==0 || (p.off_minutes>=2 && p.off_minutes<=60));
}

static inline unsigned idle_level(preferences_t p,uint32_t idle_ms,bool touched)
{
    if (idle_ms<90000) return p.normal;
    if (touched && p.off_minutes && idle_ms>=60000u*p.off_minutes) return 0;
    return p.dim;
}

static inline bool start_automatic(preferences_t p,int port,bool normal_boot)
{
    return normal_boot && preferences_valid(p) && p.automatic &&
           (port==PORT_READY || port_wake_candidate(port));
}
preferences_t preferences_read(void);
