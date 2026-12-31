#pragma once
#include "display.h"

typedef struct {
    char mode[48], addr[48], key[48], code[32], fingerprint[65];
} net_view_t;

void network_load_settings(void);
void network_start(void);
bool network_online(void);
void network_tick(const usb_snapshot_t *usb, net_view_t *view);
