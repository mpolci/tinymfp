#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef bool (*qpdl_sink_t)(void *,const uint8_t *,size_t);
typedef struct qpdl qpdl_t;
typedef struct { uint32_t bytes, crc, bands, work_bytes; uint64_t jbig_us; } qpdl_stats_t;

// No writes to USB. Pass NULL for a counting sink. A single worker owns q.
qpdl_t *qpdl_new(qpdl_sink_t sink,void *arg);
// Only for the explicitly selected one-page calibration sheet.
typedef enum { CHART_NONE, CHART_ABC, CHART_BDC, CHART_DED } chart_t;
void qpdl_calibration(qpdl_t *q,chart_t chart);
bool qpdl_start(qpdl_t *q,unsigned width,unsigned height,unsigned dpi,unsigned channels);
bool qpdl_row(qpdl_t *q,const uint8_t *pixels,unsigned repeats);
bool qpdl_end_page(qpdl_t *q);
// The sink receives the body. Prefix header once, then set result->crc.
bool qpdl_finish(qpdl_t *q,qpdl_stats_t *result,const char **header);
bool qpdl_out_of_memory(const qpdl_t *q);
void qpdl_delete(qpdl_t *q);
