#include "ui_language.h"
#include "wake.h"
#include "device_status.h"
#include "usb_print.h"
#include "usb_trace.h"
#include <stdatomic.h>
#ifdef ESP_PLATFORM
#include "ipp.h"
#include "display.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
static int64_t now_us(void) { return esp_timer_get_time(); }
static void pause_probe(void) { vTaskDelay(pdMS_TO_TICKS(250)); }
#else
extern int64_t now_us(void);
extern void pause_probe(void);
#endif

static atomic_bool active;
static atomic_uint count,elapsed,first_ready;
// Bench trial: readiness can precede acceptance of the first real document.
enum { STABLE_US=6000000, LIMIT_US=25000000 };
static _Atomic(const char *) message="";

bool wake_active(void) { return active; }
unsigned wake_count(void) { return count; }
unsigned wake_elapsed(void) { return elapsed; }
unsigned wake_first_ready(void) { return first_ready; }
const char *wake_message(void) { return message; }

// The IPP job or maintenance lock is held for this entire transaction.
// Never send a page unless the printer reports ready. No retries of either
// the zero-page wake message or the user's document.
static bool allowed(const spool_t *job)
{
    return !job || !job->allow_send || job->allow_send(false);
}

// No wake or retry while waiting for a recent job. Only a fresh 0x18
// can release the new document. Stop on removal, errors or timeout.
static bool wait_previous(const spool_t *job,int port)
{
    int64_t start=now_us();
    const int64_t limit=start+90000000;
    message=UI("Waiting for previous job", "Attesa lavoro precedente");
    USB_EVENT("wait_previous",port,job!=NULL);
    while (port_wake_candidate(port) && now_us()<limit && allowed(job)) {
        for (int i=0;i<8 && allowed(job) && now_us()<limit;i++) pause_probe();
        if (!allowed(job) || now_us()>=limit) break;
        port=read_fresh_port();
    }
    bool ok=allowed(job) && port==PORT_READY && now_us()<limit;
    message=ok?UI("USB ready", "USB disponibile"):!allowed(job)?UI("Job canceled", "Lavoro annullato"):UI("USB unavailable", "USB non disponibile");
    USB_EVENT("wait_end",(now_us()-start)/1000,port);
    return ok;
}

static bool prepare(const spool_t *job)
{
    elapsed=0;
    first_ready=0;
    message=UI("Checking Samsung", "Controllo Samsung");
    int before=read_fresh_port();
    USB_EVENT("initial",before,job!=NULL);
    if (!allowed(job)) { message=UI("Job canceled", "Lavoro annullato"); return false; }
    if (before==PORT_READY) {
        message=UI("USB ready", "USB disponibile");
        return true;
    }
    if (!port_wake_candidate(before)) {
        message=UI("Printer not ready", "Stampante non pronta");
        return false;
    }
    if (output_recent()) return wait_previous(job,before);
    message=UI("Waking Samsung", "Risveglio Samsung");
    int64_t start=now_us();
    ++count;
    USB_EVENT("wake",count,before);
    bool ok=output_wake(job);
    USB_EVENT("wake_end",count,ok);
    if (!ok) message=UI("USB transfer failed", "Invio USB non riuscito");
    else {
        message=UI("Waiting for Samsung", "Attesa Samsung");
        int64_t stable_since=-1;
        ok=false;
        while (now_us()-start<LIMIT_US && allowed(job)) {
            int port=read_fresh_port();
            int64_t t=now_us();
            if (t-start>=LIMIT_US || port==PORT_MISSING || port_fault(port)) break;
            if (port==PORT_READY) {
                if (!first_ready) first_ready=(t-start)/1000;
                if (stable_since<0) { stable_since=t; USB_EVENT("stable_start",(t-start)/1000,port); }
                if (t-stable_since>=STABLE_US) {
                    USB_EVENT("stable_ok",(t-stable_since)/1000,port);
                    ok=true;
                    break;
                }
                message=UI("Waiting for stable status", "Stabilizzazione Samsung");
            } else {
                if (stable_since>=0) USB_EVENT("stable_lost",(t-stable_since)/1000,port);
                stable_since=-1;
                message=UI("Waiting for Samsung", "Attesa Samsung");
            }
            pause_probe();
        }
        message=!allowed(job)?UI("Job canceled", "Lavoro annullato"):ok?UI("Wake confirmed", "Risveglio confermato"):UI("Wake not confirmed", "Risveglio non confermato");
    }
    elapsed=(now_us()-start)/1000;
    USB_EVENT("wake_check",elapsed,ok);
    return ok;
}

bool usb_prepare(const spool_t *job)
{
    if (!job || job->simulate || !job->target.endpoint || !job->size || !job->head) return false;
    active=true;
    bool ok=prepare(job);
    active=false;
    return ok;
}

#ifdef ESP_PLATFORM
static void attempt(void *arg)
{
    display_wake();
    prepare(NULL);
    display_wake();
    active=false;
    job_maintenance(false);
    vTaskDelete(NULL);
}

bool wake_request(void)
{
    if (!job_maintenance(true)) return false;
    active=true;
    if (xTaskCreate(attempt,"wake",6144,NULL,4,NULL)==pdPASS) return true;
    active=false;
    job_maintenance(false);
    return false;
}
#endif
