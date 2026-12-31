#pragma once
#include <stdbool.h>

// Every wake attempt is explicit, bounded and serialized with IPP and OTA.
bool wake_request(void);
bool wake_active(void);
const char *wake_message(void);
unsigned wake_count(void);
unsigned wake_elapsed(void);
unsigned wake_first_ready(void);
int read_fresh_port(void);
