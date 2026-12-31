// Memory-backed NVS model. No real board credentials are used.
#include "tls_store.h"
#include "nvs.h"
#include "esp_partition.h"
#include "psa/crypto.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned char legacy[8192];
static uint8_t active_slot, trial_slot;
static identity_t slots[2];
static bool full,corrupt;
static unsigned writes;
static const esp_partition_t part={0};
const esp_partition_t *esp_partition_find_first(int type,int subtype,const char *label)
{
    assert(type==ESP_PARTITION_TYPE_DATA && subtype==0x40 && !strcmp(label,"tls"));
    return &part;
}
esp_err_t esp_partition_read(const esp_partition_t *p,size_t off,void *dst,size_t len)
{
    assert(p==&part && off+len<=sizeof(legacy));
    memcpy(dst,legacy+off,len);
    return ESP_OK;
}
esp_err_t nvs_open(const char *ns,int mode,nvs_handle_t *h)
{
    assert(!strcmp(ns,"https") && mode==NVS_READWRITE);
    *h=1;
    return ESP_OK;
}
void nvs_close(nvs_handle_t h) { assert(h==1); }
esp_err_t nvs_commit(nvs_handle_t h) { return ESP_OK; }
static uint8_t *selector(const char *name)
{
    if (!strcmp(name,"trial")) return &trial_slot;
    assert(!strcmp(name,"active"));
    return &active_slot;
}
esp_err_t nvs_set_u8(nvs_handle_t h,const char *name,uint8_t v)
{
    *selector(name)=v;
    return ESP_OK;
}
esp_err_t nvs_get_u8(nvs_handle_t h,const char *name,uint8_t *v)
{
    *v=*selector(name);
    return *v?ESP_OK:ESP_ERR_NVS_NOT_FOUND;
}
static identity_t *pair(const char *key)
{
    if (!strcmp(key,"pair1")) return slots;
    assert(!strcmp(key,"pair2"));
    return slots+1;
}
esp_err_t nvs_set_blob(nvs_handle_t h,const char *key,const void *p,size_t len)
{
    if (full) return ESP_FAIL;
    assert(len==sizeof(identity_t));
    memcpy(pair(key),p,len);
    writes++;
    return ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t h,const char *key,void *p,size_t *len)
{
    assert(*len==sizeof(identity_t));
    memcpy(p,pair(key),*len);
    if (corrupt) ((char *)p)[0]=0;
    return ESP_OK;
}

int main(void)
{
    memset(legacy,0xff,sizeof(legacy));
    assert(tls_load()==ESP_OK && active_slot==1 && writes==1);
    identity_t original=*tls_current(),next;
    assert(tls_load()==ESP_OK && writes==1 && !strcmp(original.pem,tls_current()->pem));
    assert(certificate_generate(&next,time(NULL)));
    certificate_info_t preview;
    char body[4096];
    int n=snprintf(body,sizeof(body),"U%lld%s%c%s",(long long)time(NULL),next.pem,0,next.key);
    assert(n>0 && n<sizeof(body));
    assert(!tls_prepare(body,10,&preview));
    assert(!tls_prepare(body,11,&preview));
    assert(!tls_prepare(body,n+1,&preview));
    assert(!tls_prepare("G0000000000",11,&preview));
    full=true;
    assert(!tls_prepare(body,n,&preview));
    full=false;
    corrupt=true;
    assert(!tls_prepare(body,n,&preview));
    corrupt=false;
    assert(tls_prepare(body,n,&preview));
    assert(!tls_try_staged("wrong") && tls_try_staged(preview.fingerprint));
    assert(tls_load()==ESP_OK && tls_trial() && trial_slot==0);
    assert(!strcmp(next.pem,tls_current()->pem));
    assert(tls_load()==ESP_OK && !tls_trial() && !strcmp(original.pem,tls_current()->pem));
    assert(tls_prepare(body,n,&preview) && tls_try_staged(preview.fingerprint));
    assert(tls_load()==ESP_OK && tls_confirm() && active_slot==2);
    assert(tls_load()==ESP_OK && !tls_trial() && !strcmp(next.pem,tls_current()->pem));
    active_slot=0;
    memset(legacy,0,sizeof(legacy));
    strcpy((char *)legacy,original.pem);
    strcpy((char *)legacy+4096,original.key);
    assert(tls_load()==ESP_OK && active_slot==0 && !strcmp(original.pem,tls_current()->pem));
    body[0]='G';
    assert(tls_prepare(body,11,&preview) && tls_try_staged(preview.fingerprint));
    assert(tls_load()==ESP_OK && tls_trial() && tls_current()->generated);
    assert(!strcmp(tls_info()->fingerprint,preview.fingerprint));
    assert(tls_load()==ESP_OK && !tls_trial() && !strcmp(original.pem,tls_current()->pem));
    printf("First boot, reuse, storage errors, rollback, confirmation and legacy identity OK\n");
}
