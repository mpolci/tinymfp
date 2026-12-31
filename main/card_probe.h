#pragma once
#include <stddef.h>
// Called only on demand by the serialized admin server with maintenance held.
int card_probe(char *out,size_t cap);
int card_drive(void);
