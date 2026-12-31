#pragma once
#include "ipp.h"
#include "gesture.h"
#include "usb_print.h"

typedef struct {
    const char *network,*url,*code,*access_key,*summary,*wake,*firmware,*hardware,*fingerprint;
    const char *devices[4];
    job_view_t job;
    paper_mode_t mode;
    int port;
    bool usb_ok,present,via,automatic,touch,diagnostics;
    const char *samsung_label,*samsung_code;
    const char *engine; // Phase already matched to the displayed job by its ID.
    bool samsung_verified;
    unsigned samsung_level;
    bool toner_valid,toner_busy;
    uint8_t toner[4]; // Estimated percentages in Samsung order: K, C, M, Y.
    unsigned seconds,free_mb,sd_jobs,sd_bytes,claims,sends,brightness;
} panel_view_t;

panel_action_t panel_button(const panel_view_t *p);
void panel_progress(unsigned percent);
void panel_create(void);
void panel_render(const panel_view_t *p);
