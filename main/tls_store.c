#include "tls_store.h"
#include "esp_partition.h"
#include "nvs.h"
#include "psa/crypto.h"
#include <stdlib.h>
#include <string.h>

// The original 8 KiB TLS partition is read-only. Slot numbers 1 and 2
// refer to separate key/certificate pairs in NVS. A selector is committed
// only after readback. A trial selector is consumed BEFORE using its key.
static identity_t current;
static certificate_info_t info;
static uint8_t active,trial;
static char staged[65];

const identity_t *tls_current(void) { return &current; }
const certificate_info_t *tls_info(void) { return &info; }
bool tls_trial(void) { return trial!=0; }

static bool select_slot(nvs_handle_t h,const char *name,uint8_t slot)
{
    return nvs_set_u8(h,name,slot)==ESP_OK && nvs_commit(h)==ESP_OK;
}

static const char *record(uint8_t slot) { return slot==1?"pair1":"pair2"; }
static uint8_t other(void) { return active==1?2:1; }

static bool load_pair(nvs_handle_t h,uint8_t slot,identity_t *id)
{
    size_t n=sizeof(*id);
    return (slot==1 || slot==2) && nvs_get_blob(h,record(slot),id,&n)==ESP_OK && n==sizeof(*id);
}

static bool save_pair(nvs_handle_t h,uint8_t slot,const identity_t *id)
{
    identity_t *copy=calloc(1,sizeof(*copy));
    if (!copy) return false;
    bool ok=nvs_set_blob(h,record(slot),id,sizeof(*id))==ESP_OK &&
            nvs_commit(h)==ESP_OK && load_pair(h,slot,copy) && !memcmp(copy,id,sizeof(*copy));
    explicit_bzero(copy,sizeof(*copy));
    free(copy);
    return ok;
}

static esp_err_t load_default(nvs_handle_t h)
{
    if (active) {
        if (!load_pair(h,active,&current) || !certificate_check(&current,&info,0))
            return ESP_ERR_INVALID_STATE;
        return ESP_OK;
    }
    const esp_partition_t *part=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,0x40,"tls");
    if (part) {
        esp_err_t err=esp_partition_read(part,0,current.pem,sizeof(current.pem));
        if (err==ESP_OK) err=esp_partition_read(part,4096,current.key,sizeof(current.key));
        if (err!=ESP_OK) return err;
        if (current.pem[0]=='-' && current.key[0]=='-') {
            current.generated=0;
            return certificate_check(&current,&info,0)?ESP_OK:ESP_ERR_INVALID_STATE;
        }
    }
    // A cold board has no wall clock or network yet. Anchor the first
    // identity to the build timestamp. Renewals use the operator's clock.
    if (!certificate_generate(&current,TLS_BUILD_TIME) ||
        !certificate_check(&current,&info,TLS_BUILD_TIME) ||
        !save_pair(h,1,&current) || !select_slot(h,"active",1)) return ESP_FAIL;
    active=1;
    return ESP_OK;
}

esp_err_t tls_load(void)
{
    if (psa_crypto_init()!=PSA_SUCCESS) return ESP_FAIL;
    nvs_handle_t h;
    esp_err_t err=nvs_open("https",NVS_READWRITE,&h);
    if (err!=ESP_OK) return err;
    active=trial=0;
    staged[0]=0;
    err=nvs_get_u8(h,"active",&active);
    if (err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND) goto done;
    uint8_t next=0;
    err=nvs_get_u8(h,"trial",&next);
    if (err!=ESP_OK && err!=ESP_ERR_NVS_NOT_FOUND) goto done;
    if (next && select_slot(h,"trial",0) && next==other() &&
        load_pair(h,next,&current) && certificate_check(&current,&info,0)) {
        trial=next;
        err=ESP_OK;
    } else {
        memset(&current,0,sizeof(current));
        err=load_default(h);
    }
done:
    nvs_close(h);
    return err;
}

static bool tls_stage(identity_t *id,time_t now,certificate_info_t *preview)
{
    staged[0]=0;
    if (trial || !now || !certificate_check(id,preview,now) ||
        !strcmp(preview->fingerprint,info.fingerprint)) return false;
    nvs_handle_t h;
    if (nvs_open("https",NVS_READWRITE,&h)!=ESP_OK) return false;
    bool ok=save_pair(h,other(),id);
    nvs_close(h);
    if (ok) memcpy(staged,preview->fingerprint,sizeof(staged));
    return ok;
}

// A 10-digit Unix timestamp from the local browser precedes the optional
// PEM upload. The two PEM files are separated by a single NUL.
bool tls_prepare(char *body,size_t n,certificate_info_t *preview)
{
    if (n<11) return false;
    time_t now=0;
    for (int i=1;i<=10;i++) {
        if (body[i]<'0' || body[i]>'9') return false;
        now=now*10+(body[i]-'0');
    }
    if (now<TLS_BUILD_TIME-86400 || now>4102444800LL) return false;
    identity_t *id=calloc(1,sizeof(*id));
    if (!id) return false;
    bool ok=false;
    if (body[0]=='G' && n==11) ok=certificate_generate(id,now);
    if (body[0]=='U' && n>12) {
        char *pem=body+11,*sep=memchr(pem,0,n-11);
        if (sep && sep>pem && sep-pem<sizeof(id->pem)) {
            size_t key_len=body+n-sep-1;
            if (key_len && key_len<sizeof(id->key) && !memchr(sep+1,0,key_len)) {
                memcpy(id->pem,pem,sep-pem);
                memcpy(id->key,sep+1,key_len);
                ok=true;
            }
        }
    }
    if (ok) ok=tls_stage(id,now,preview);
    explicit_bzero(id,sizeof(*id));
    free(id);
    return ok;
}

bool tls_try_staged(const char *fingerprint)
{
    if (trial || !staged[0] || strcmp(staged,fingerprint)) return false;
    nvs_handle_t h;
    if (nvs_open("https",NVS_READWRITE,&h)!=ESP_OK) return false;
    bool ok=select_slot(h,"trial",other());
    nvs_close(h);
    return ok;
}

bool tls_confirm(void)
{
    if (!trial) return false;
    nvs_handle_t h;
    if (nvs_open("https",NVS_READWRITE,&h)!=ESP_OK) return false;
    bool ok=select_slot(h,"active",trial);
    nvs_close(h);
    if (ok) { active=trial; trial=0; }
    return ok;
}
