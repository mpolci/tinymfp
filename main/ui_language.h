#pragma once
#include <stdbool.h>

// Read once before starting the display, USB or network tasks.
#ifdef ESP_PLATFORM
extern bool ui_italian;
#elif !defined(ui_italian)
#define ui_italian false
#endif
#define UI(en, it) (ui_italian ? (it) : (en))
