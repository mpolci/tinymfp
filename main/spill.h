#pragma once
#include "usb_print.h"

// Optional storage for the portion past SPOOL_LIMIT. One IPP worker owns it.
enum { JOB_LIMIT=64*1024*1024 };
typedef struct spill spill_t;
spill_t *spill_create(void);
bool spill_append(spill_t *f,const uint8_t *bytes,size_t n);
bool spill_seal(spill_t *f,const uint8_t *carry,size_t n,uint32_t *crc);
bool spill_replay(spill_t *f,packet_writer_t writer,void *arg);
bool spill_close(spill_t *f);
unsigned spill_verified_bytes(void);
unsigned spill_verified_jobs(void);
unsigned spill_cleanup_errors(void);
