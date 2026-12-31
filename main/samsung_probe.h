#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

// Read-only vendor requests. Callers cannot choose wValue, interface or length.
static inline unsigned samsung_request(char kind)
{
    switch (kind) {
        case 'J': return 0x05;
        case 'B': return 0xac;
        case 'V': return 0x56;
        case 'E': return 0xe0;
        case 'I': return 0x100; // Printer Class GET_DEVICE_ID, not a vendor command
        default: return 0;
    }
}
static inline unsigned samsung_length(unsigned request)
{
    return request==0xac?8:request==5 || request==0x56 || request==0xe0 || request==0x100?255:0;
}
int samsung_report(char *dst,size_t cap,unsigned request,const uint8_t *data,
                   unsigned bytes,const char *error,int64_t stamp);
bool samsung_supports_counts(const uint8_t *data,unsigned bytes);
bool samsung_supports_version(const uint8_t *data,unsigned bytes);
bool samsung_supports_ampv(const uint8_t *data,unsigned bytes);
#ifdef ESP_PLATFORM
int samsung_probe(char kind,char *dst,size_t cap);
#endif
