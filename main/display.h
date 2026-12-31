#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "gesture.h"

typedef struct {
    esp_err_t error;
    unsigned count;
    bool via, printer;
    uint16_t last_vid, last_pid;
    char devices[4][48];
} usb_snapshot_t;

void display_init(void);
void display_update(const usb_snapshot_t *state, unsigned seconds);

void touch_start(void);
bool touch_online(void);
unsigned touch_count(void);
bool touch_poll(contact_t *p);
bool display_wake_pending(void);
bool display_diagnostics(void);
void display_wake(void);
bool display_tick(void);
unsigned display_brightness(void);
