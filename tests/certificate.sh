#!/bin/bash
# Host build of the Mbed TLS 4.1 sources included with ESP-IDF 6.1.
set -eu
cd "$(dirname "$0")/.."
mb="${IDF_PATH:?Set IDF_PATH to ESP-IDF 6.1}/components/mbedtls/mbedtls"
out=build/host-mbed
mkdir -p "$out/tf-psa-crypto/include/mbedtls" "$out/mock"
# Espressif's extra hardware headers are not needed by the host build.
for h in bignum ecp; do
    echo "#include \"mbedtls/private/$h.h\"" > "$out/tf-psa-crypto/include/mbedtls/$h.h"
done
cmake -S "$mb" -B "$out" -DGEN_FILES=OFF -DENABLE_TESTING=OFF -DENABLE_PROGRAMS=OFF -DMBEDTLS_FATAL_WARNINGS=OFF
cmake --build "$out" -j4
cat > "$out/mock/esp_err.h" <<'HEAD'
#pragma once
typedef int esp_err_t;
enum {ESP_OK=0,ESP_FAIL=-1,ESP_ERR_INVALID_STATE=1,ESP_ERR_NVS_NOT_FOUND=2};
HEAD
cat > "$out/mock/nvs.h" <<'HEAD'
#include <stddef.h>
#include <string.h>
#define explicit_bzero(p,n) memset(p,0,n)
typedef int nvs_handle_t;
enum {NVS_READWRITE=1};
esp_err_t nvs_open(const char *,int,int *);
void nvs_close(int);
esp_err_t nvs_commit(int);
esp_err_t nvs_set_u8(int,const char *,uint8_t);
esp_err_t nvs_get_u8(int,const char *,uint8_t *);
esp_err_t nvs_set_blob(int,const char *,const void *,size_t);
esp_err_t nvs_get_blob(int,const char *,void *,size_t *);
HEAD
cat > "$out/mock/esp_partition.h" <<'HEAD'
#include <stddef.h>
typedef int esp_partition_t;
enum {ESP_PARTITION_TYPE_DATA=1};
const esp_partition_t *esp_partition_find_first(int,int,const char *);
esp_err_t esp_partition_read(const esp_partition_t *,size_t,void *,size_t);
HEAD
compile() {
    clang -Wall -Werror -fsanitize=address,undefined -Imain -I"$out/mock" -I"$mb/include" \
        -I"$mb/tf-psa-crypto/include" -I"$mb/tf-psa-crypto/drivers/builtin/include" \
        -DTLS_BUILD_TIME="$(date +%s)LL" main/certificate.c "$@" -L"$out/library" -lmbedx509 -ltfpsacrypto
}
compile tests/certificate.c -o "$out/check"
"$out/check" > "$out/public.pem"
openssl x509 -in "$out/public.pem" -noout -checkhost tinymfp.local -checkip 192.168.4.1
openssl verify -CAfile "$out/public.pem" -verify_hostname tinymfp.local "$out/public.pem"
openssl verify -CAfile "$out/public.pem" -verify_ip 192.168.4.1 "$out/public.pem"
compile main/tls_store.c tests/certificate_store.c -o "$out/store"
"$out/store"
compile main/https_check.c tests/https_check.c -L"$out/library" -lmbedtls -o "$out/probe"
python3 tests/https_check.py
