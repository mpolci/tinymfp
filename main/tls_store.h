#pragma once
#include <stddef.h>
#include "certificate.h"
#include "esp_err.h"

// Called before starting HTTPS. Subsequent mutations are serialized by
// the single HTTPS worker. No changes to the running key occur in place.
esp_err_t tls_load(void);
const identity_t *tls_current(void);
const certificate_info_t *tls_info(void);
bool tls_trial(void);
bool tls_prepare(char *body,size_t n,certificate_info_t *preview);
bool tls_try_staged(const char *fingerprint);
bool tls_confirm(void);
