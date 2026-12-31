#pragma once
#include <stddef.h>
#include <stdint.h>
#include "usb_print.h"

// Only fixed numeric fields from cached descriptors. No strings or payload.
void trace_device(printer_port_t port,const uint8_t *cfg,size_t size);
void trace_event(const char *name,int a,int b);
size_t trace_json(char *buf,size_t capacity,unsigned boot);

#if defined(ESP_PLATFORM) || defined(TEST_USB_TRACE)
#define USB_EVENT(name,a,b) trace_event(name,a,b)
#else
#define USB_EVENT(name,a,b) ((void)0)
#endif
