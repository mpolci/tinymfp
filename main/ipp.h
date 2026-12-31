#pragma once
#include <stddef.h>
#include "qpdl.h"
#include <stdint.h>
#include <stdbool.h>
#define PRINTER_NAME "TinyMFP (Samsung CLP-365)"
#define P4_HOST "tinymfp"
#define URF_FEATURES "V1.4,W8,SRGB24,RS300-600,DM1"
typedef struct {
    uint32_t id, bytes, pages, width, height, dpi, bits;
    uint32_t elapsed_ms, receive_ms, render_ms, usb_ms;
    bool rgb, physical;
    qpdl_stats_t output;
} print_info_t;

typedef struct {
    uint32_t id,state,page,total,percent;
    bool simulate,cancelable;
    const char *message;
} job_view_t;
void ipp_serve(int fd);
unsigned printer_pages_sent(void);
job_view_t job_view(void);
bool job_cancel(uint32_t id);
void job_network_lost(void);
bool job_set_mode(unsigned mode);
bool job_panel_mode(bool enable,uint32_t displayed_job);
bool job_sample(unsigned id);
bool job_maintenance(bool enable);
bool job_usb_idle(void);
void print_received(const print_info_t *info);
#ifdef ESP_PLATFORM
void printer_start(void);
void printer_summary(char *line, size_t capacity, bool details);
#endif
