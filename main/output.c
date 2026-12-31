#include "ui_language.h"
#include "usb_print.h"
#include "samples.h"
#if defined(ESP_PLATFORM) || defined(TEST_SPILL)
#define USE_SPILL 1
#include "spill.h"
#else
#define USE_SPILL 0
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "psa/crypto.h"
#include "esp_timer.h"
#include "esp_rom_crc.h"
#include "freertos/FreeRTOS.h"
static portMUX_TYPE guard=portMUX_INITIALIZER_UNLOCKED;
#define LOCK() portENTER_CRITICAL(&guard)
#define UNLOCK() portEXIT_CRITICAL(&guard)
static int64_t now(void) { return esp_timer_get_time()/1000000; }
#else
#include <pthread.h>
#include <zlib.h>
#include <CommonCrypto/CommonDigest.h>
static pthread_mutex_t guard=PTHREAD_MUTEX_INITIALIZER;
#define LOCK() pthread_mutex_lock(&guard)
#define UNLOCK() pthread_mutex_unlock(&guard)
extern int64_t test_seconds;
static int64_t now(void) { return test_seconds; }
#endif

// Only accept a single unambiguous printer interface, alt 0, bulk OUT.
// Never select a drive or another printer merely by endpoint number.
bool printer_port(const uint8_t *config,size_t size,uint16_t vid,uint16_t pid,printer_port_t *port)
{
    if (!config || !port || !port->address || vid!=0x04e8 || pid!=0x331a ||
        size<9 || config[0]!=9 || config[1]!=2 || size!=(size_t)(config[2]+256*config[3])) return false;
    bool printer=false;
    uint8_t iface=0,ep=0,selected=0;
    for (size_t i=9;i<size;) {
        const uint8_t *d=config+i;
        if (size-i<2 || d[0]<2 || d[0]>size-i) return false;
        if (d[1]==4) {
            if (d[0]<9) return false;
            iface=d[2];
            printer=d[3]==0 && d[5]==7 && d[6]==1 && (d[7]==1 || d[7]==2);
        } else if (printer && d[1]==5) {
            if (d[0]<7) return false;
            if (d[2]>0 && d[2]<=15 && (d[3]&3)==2 && (d[4] || d[5])) {
                if (ep) return false;
                ep=d[2]; selected=iface;
            }
        }
        i+=d[0];
    }
    if (!ep) return false;
    port->interface=selected;
    port->endpoint=ep;
    return true;
}

enum { PACKET = 8192 };
struct packet { packet_t *next; size_t len; uint8_t bytes[PACKET]; };
static printer_port_t port;
static unsigned generation;
static int64_t deadline;
static int64_t last_document=-1;

// A 0x98 was still present 31 seconds after an accepted two-page job.
// Don't use an ambiguous sample as a wake request just after Bulk OUT.
bool output_recent(void)
{
    int64_t t=now();
    LOCK();
    bool recent=last_document>=0 && t-last_document<120;
    UNLOCK();
    return recent;
}
static bool automatic;
static unsigned selected_sample;
static const char *result="";

// Do not invalidate the generation of a document already going to USB.
// Only an idle, unrestricted automatic session may survive a link loss.
void output_network_lost(bool physical)
{
    int64_t t=now();
    LOCK();
    bool recent=last_document>=0 && t-last_document<120;
    if (physical || selected_sample || deadline || (automatic && recent)) {
        deadline=0;
        selected_sample=0;
        automatic=false;
        result=UI("Paused after Wi-Fi loss", "Pausa dopo perdita Wi-Fi");
    }
    UNLOCK();
}

void output_detected(printer_port_t target)
{
    LOCK();
    if (memcmp(&port,&target,sizeof(port))) {
        port=target;
        last_document=-1;
        generation++;
        deadline=0;
        automatic=false;
        selected_sample=0;
        result=UI("Paused", "In pausa");
    }
    UNLOCK();
}

bool output_arm(bool enable)
{
    return output_mode_set(enable?PAPER_ONCE:PAPER_PAUSED);
}

// Same automatic path, restricted to two authenticated samples. A zero
// deadline during an active pair means the current job owns the spool.
static void expire_pair(int64_t t)
{
    if (automatic && selected_sample && deadline && t>=deadline) {
        automatic=false;
        selected_sample=0;
        deadline=0;
        result=UI("Paused", "In pausa");
    }
}

paper_mode_t output_mode(void)
{
    int64_t t=now();
    LOCK();
    expire_pair(t);
    paper_mode_t mode=automatic?PAPER_AUTO:deadline<=t?PAPER_PAUSED:selected_sample?PAPER_SAMPLE:PAPER_ONCE;
    UNLOCK();
    return mode;
}

bool output_sample(unsigned id)
{
    if (id>SAMPLE_COUNT && id!=SAMPLE_PAIR && id!=SAMPLE_OBSERVE) return false;
    int64_t t=now();
    LOCK();
    expire_pair(t);
    bool ok=id ? (port.endpoint && deadline<=t && !automatic) : selected_sample!=0;
    if (ok) {
        ++generation;
        automatic=id==SAMPLE_PAIR;
        selected_sample=automatic?1:id;
        deadline=id?t+30:0;
        result=UI("Paused", "In pausa");
    }
    UNLOCK();
    return ok;
}

bool output_mode_set(paper_mode_t mode)
{
    if (mode!=PAPER_PAUSED && mode!=PAPER_ONCE && mode!=PAPER_AUTO) return false;
    int64_t until=now()+120;
    LOCK();
    bool ok=mode==PAPER_PAUSED || port.endpoint;
    if (ok) {
        ++generation;
        selected_sample=0;
        automatic=mode==PAPER_AUTO;
        deadline=mode==PAPER_ONCE?until:0;
        result=UI("Paused", "In pausa");
    }
    UNLOCK();
    return ok;
}

void output_status(char *label,size_t size,bool *present,bool *armed,bool *sample_pair)
{
    int64_t t=now();
    LOCK();
    expire_pair(t);
    printer_port_t current=port;
    *present=current.endpoint!=0;
    *armed=*present && (automatic || deadline>t);
    if (sample_pair) *sample_pair=automatic && selected_sample;
    const char *text=automatic && selected_sample?UI("Automatic test 01+02", "Prova automatica 01+02"):
                     automatic?UI("Automatic printing", "Stampa automatica"):
                     *armed && selected_sample?UI("Mac test", "Prova Mac"):
                     *armed?UI("Next job on paper", "Prossimo lavoro su carta"):
                     result[0]?result:UI("Paused", "In pausa");
    UNLOCK();
    if (*present) snprintf(label,size,"%s / USB IF %u OUT 0x%02X",text,current.interface,current.endpoint);
    else snprintf(label,size,UI("Paused / Samsung USB absent", "In pausa / Samsung USB assente"));
}

void output_begin(spool_t *s)
{
    *s=(spool_t){0};
    int64_t t=now();
    LOCK();
    expire_pair(t);
    if (port.endpoint && ((automatic && !selected_sample) || deadline>t)) {
        deadline=0;
        s->observe_in=selected_sample==SAMPLE_OBSERVE;
        s->sample=s->observe_in?1:selected_sample;
        if (!automatic) selected_sample=0;
        s->generation=generation;
        s->target=port;
        result=UI("Preparing print", "Preparazione stampa");
    }
    UNLOCK();
}

bool output_bytes(void *arg,const uint8_t *p,size_t n)
{
    spool_t *s=arg;
    if (!s->target.endpoint && !s->simulate) return false;
#if USE_SPILL
    size_t max=s->sample?SPOOL_LIMIT:JOB_LIMIT;
#else
    size_t max=SPOOL_LIMIT;
#endif
    if (s->size>max || n>max-s->size) { s->too_large=true; return false; }
    while (n) {
#if USE_SPILL
        if (s->size>=SPOOL_LIMIT) {
            if (!s->spill) s->spill=spill_create();
            if (!s->spill || !spill_append(s->spill,p,n)) { s->storage_error=true; return false; }
            s->size+=n;
            return true;
        }
#endif
        if (!s->tail || s->tail->len==PACKET) {
#ifdef ESP_PLATFORM
            if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM)<2*1024*1024+sizeof(packet_t)) {
                s->no_memory=true;
                return false;
            }
            packet_t *b=heap_caps_malloc(sizeof(*b),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
            packet_t *b=malloc(sizeof(*b));
#endif
            if (!b) { s->no_memory=true; return false; }
            b->len=0; b->next=NULL;
            if (s->tail) s->tail->next=b;
            else s->head=b;
            s->tail=b;
        }
        size_t m=PACKET-s->tail->len;
        if (m>n) m=n;
        memcpy(s->tail->bytes+s->tail->len,p,m);
        s->tail->len+=m;
        p+=m; n-=m; s->size+=m;
    }
    return true;
}

// Insert the job header without allocating a second copy of the raster.
// Carry at most one header across packets. All but the last stay 8192 B.
bool output_prefix(spool_t *s,const char *prefix,uint32_t *crc)
{
    uint8_t carry[256],next[256];
    size_t n=strlen(prefix);
    if (!n || n>sizeof(carry) || !s->head) return false;
    memcpy(carry,prefix,n);
    // Fill only the RAM side. The final displaced bytes head the SD tail.
    size_t pad=n;
#if USE_SPILL
    if (s->size>JOB_LIMIT-n) { s->too_large=true; return false; }
    if (s->size>SPOOL_LIMIT-n) {
        if (s->sample) { s->too_large=true; return false; }
        if (!s->spill) s->spill=spill_create();
        if (!s->spill) { s->storage_error=true; return false; }
        pad=s->size<SPOOL_LIMIT?SPOOL_LIMIT-s->size:0;
    }
#endif
    if (pad && !output_bytes(s,carry,pad)) return false;
    *crc=0;
    for (packet_t *b=s->head;b;b=b->next) {
        size_t take=b->len<n?b->len:n;
        if (b->next || s->spill) memcpy(next,b->bytes+PACKET-n,n);
        memmove(b->bytes+take,b->bytes,b->len-take);
        memcpy(b->bytes,carry,take);
        if (b->next || s->spill) memcpy(carry,next,n);
#ifdef ESP_PLATFORM
        *crc=esp_rom_crc32_le(*crc,b->bytes,b->len);
#else
        *crc=(uint32_t)crc32(*crc,b->bytes,(unsigned)b->len);
#endif
    }
#if USE_SPILL
    if (s->spill) {
        if (!spill_seal(s->spill,carry,n-pad,crc)) { s->storage_error=true; return false; }
        s->size+=n-pad;
    }
#endif
    return true;
}

typedef struct { spool_t *spool; packet_writer_t writer; void *arg; } delivery_t;
static bool deliver(void *ctx,const uint8_t *p,size_t n,bool last)
{
    delivery_t *d=ctx;
    LOCK();
    bool valid=d->spool->generation==generation;
    UNLOCK();
    return valid && d->writer(d->arg,p,n,last);
}

bool spool_write(spool_t *s,packet_writer_t writer,void *arg)
{
    if (!s->head || s->simulate) return false;
    delivery_t d={s,writer,arg};
    for (packet_t *b=s->head;b;b=b->next)
        if (!deliver(&d,b->bytes,b->len,!b->next && !s->spill)) return false;
#if USE_SPILL
    if (s->spill) return spill_replay(s->spill,deliver,&d);
#endif
    return true;
}

static void release(spool_t *s)
{
#if USE_SPILL
    if (s->spill) spill_close(s->spill);
#endif
    while (s->head) {
        packet_t *next=s->head->next;
        free(s->head);
        s->head=next;
    }
    *s=(spool_t){0};
}

// Fixed zero-page QPDL stream. Only the job delimiter follows ENTER.
// No page header, form feed, reset or persistent printer setting.
bool output_wake(const spool_t *job)
{
    static const uint8_t signal[]="\033%-12345X@PJL ENTER LANGUAGE = QPDL\r\n\x09\033%-12345X";
    spool_t s={0};
    int64_t t=now();
    LOCK();
    bool allowed=job ? (!job->simulate && job->size && job->head &&
        job->generation==generation && !memcmp(&port,&job->target,sizeof(port))) :
        (!automatic && deadline<=t);
    if (port.endpoint && allowed) {
        s.generation=generation;
        s.target=port;
    }
    UNLOCK();
    bool ok=s.target.endpoint && output_bytes(&s,signal,sizeof(signal)-1) && usb_print(&s);
    release(&s);
    return ok;
}

static bool sample_matches(const spool_t *s)
{
    if (!s->sample || s->sample>SAMPLE_COUNT) return false;
    const unsigned char *expected=sample_hashes[s->sample-1];
#ifdef ESP_PLATFORM
    psa_hash_operation_t hash=PSA_HASH_OPERATION_INIT;
    bool ok=psa_hash_setup(&hash,PSA_ALG_SHA_256)==PSA_SUCCESS;
    for (packet_t *b=s->head;ok && b;b=b->next)
        ok=psa_hash_update(&hash,b->bytes,b->len)==PSA_SUCCESS;
    ok=ok && psa_hash_verify(&hash,expected,32)==PSA_SUCCESS;
    psa_hash_abort(&hash);
    return ok;
#else
    CC_SHA256_CTX hash;
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256_Init(&hash);
    for (packet_t *b=s->head;b;b=b->next)
        CC_SHA256_Update(&hash,b->bytes,(CC_LONG)b->len);
    CC_SHA256_Final(digest,&hash);
    return !memcmp(digest,expected,32);
#endif
}

bool output_finish(spool_t *s,bool valid)
{
    // Same allocations for diagnostics, with no route to the USB writer.
    if (s->simulate || !s->target.endpoint) {
        release(s);
        return valid;
    }
    LOCK();
    bool enabled=s->generation==generation;
    if (enabled) result=UI("Sending over USB", "Invio USB");
    UNLOCK();
    // Only validated real jobs may trigger a preflight. Recheck the
    // generation after a possible wake before transmitting any page.
    bool match=!s->sample || (valid && enabled && sample_matches(s));
    bool ready=match && valid && enabled && s->size && usb_prepare(s);
    LOCK();
    enabled=s->generation==generation;
    UNLOCK();
    bool canceled=valid && s->allow_send && !s->allow_send(ready && enabled);
    bool sent=ready && enabled && !canceled && usb_print(s);
    int64_t finished=now();
    LOCK();
    if (s->generation==generation) {
        if (sent) last_document=finished;
        if (automatic && selected_sample) {
            if (sent && s->sample==1) {
                selected_sample=2;
                deadline=finished+30;
            } else {
                automatic=false;
                selected_sample=0;
                deadline=0;
            }
        } else if (!sent && valid && !canceled) automatic=false;
        result=sent?UI("USB transfer complete", "Invio USB completato"):canceled?UI("Job canceled", "Lavoro annullato"):!match?UI("Mac test rejected", "Prova Mac rifiutata"):valid?UI("USB transfer error", "Errore invio USB"):UI("Job discarded", "Lavoro scartato");
    }
    UNLOCK();
    release(s);
    return sent;
}
