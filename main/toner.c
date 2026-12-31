#include "toner.h"
#include "ipp.h"
#include "usb_print.h"
#include "device_status.h"
#include "usb_trace.h"
#include <pthread.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#else
extern int64_t esp_timer_get_time(void);
#endif

static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static toner_view_t last={.state="idle"};
static int64_t deadline,next_sample;
static bool queued,manual,sampled,refresh;

static const samsung_status_t statuses[]={
#include "samsung_rows.inc"
};
static const samsung_status_t unknown={0,0,"Unknown","Unknown status","Stato sconosciuto","",1,false,true};
_Static_assert(sizeof(statuses)/sizeof(*statuses)==88,"Incomplete CLP-365 status table");

const samsung_status_t *samsung_decode(const uint8_t prefix[4])
{
    uint32_t word=((uint32_t)prefix[0]<<24)|((uint32_t)prefix[1]<<16)|
                  ((uint32_t)prefix[2]<<8)|prefix[3];
    if (!word || word==UINT32_MAX) return NULL;
    const samsung_status_t *match=NULL;
    for (size_t i=0;i<sizeof(statuses)/sizeof(*statuses);i++) {
        const samsung_status_t *s=&statuses[i];
        if (((word^s->value)&s->mask)!=0) continue;
        // The XML may mask the entire first byte. Do not label conflicting
        // warning/error flags as Ready. The high bit is independent.
        if ((prefix[0]&7) && ((word^s->value)&0x07000000U)) return &unknown;
        if (match) return &unknown;
        match=s;
    }
    return match?match:&unknown;
}

void toner_refresh(void)
{
    pthread_mutex_lock(&lock);
    if (!last.busy) refresh=true;
    pthread_mutex_unlock(&lock);
}

toner_view_t toner_view(void)
{
    pthread_mutex_lock(&lock);
    toner_view_t result=last;
    // Keep a background update invisible to the button and the dashboard.
    result.busy &= manual;
    pthread_mutex_unlock(&lock);
    if (result.samsung && (result.sends!=printer_sends() ||
        esp_timer_get_time()-result.measured_us>35000000))
        result=(toner_view_t){.state="idle"};
    return result;
}

bool toner_request(void)
{
    if (!job_maintenance(true)) return false;
    if (printer_port_status()==PORT_MISSING) {
        job_maintenance(false);
        return false;
    }
    pthread_mutex_lock(&lock);
    if (last.busy) {
        pthread_mutex_unlock(&lock);
        job_maintenance(false);
        return false;
    }
    refresh=false;
    last=(toner_view_t){.state="reading",.busy=true};
    manual=queued=true;
    deadline=esp_timer_get_time()+3000000;
    pthread_mutex_unlock(&lock);
    return true;
}

bool toner_queued(void)
{
    pthread_mutex_lock(&lock);
    bool take=queued && esp_timer_get_time()<deadline;
    if (take) queued=false;
    pthread_mutex_unlock(&lock);
    return take;
}

// Called only by the EP0 owner, immediately before submitting a transfer.
// The job lock is sampled outside the toner lock. It must remain possible
// to accept a new IPP job while the transfer is in progress.
bool toner_background(void)
{
    int port=printer_port_status();
    if (port<0 || !job_usb_idle()) return false;
    unsigned sends=printer_sends();
    pthread_mutex_lock(&lock);
    bool take=!last.busy && (!sampled || refresh || last.sends!=sends ||
                             esp_timer_get_time()>=next_sample);
    if (take) {
        refresh=manual=false;
        last.busy=true;
    }
    pthread_mutex_unlock(&lock);
    return take;
}

void toner_expire(void)
{
    pthread_mutex_lock(&lock);
    bool expired=queued && esp_timer_get_time()>=deadline;
    pthread_mutex_unlock(&lock);
    if (expired) toner_complete("timeout",NULL,0);
}

void toner_disconnect(void)
{
    pthread_mutex_lock(&lock);
    bool release=last.busy && manual;
    sampled=queued=manual=refresh=false;
    last=(toner_view_t){.state="offline"};
    pthread_mutex_unlock(&lock);
    if (release) job_maintenance(false);
}

void toner_complete(const char *error,const uint8_t *data,unsigned bytes)
{
    toner_view_t result={.state=error?error:"invalid",.bytes=bytes,.sends=printer_sends(),
                         .measured_us=esp_timer_get_time()};
    if (!error && data && bytes>=8 && bytes<=TONER_CAPACITY) {
        memcpy(result.raw,data,8);
        result.samsung=samsung_decode(data);
        result.valid=result.samsung && result.samsung->show_toner;
        for (int i=4;i<8;i++) if (data[i]>100) result.valid=false;
        if (result.valid) result.state="ok";
        else if (result.samsung && !result.samsung->show_toner) result.state="hidden";
    }
    // Poll only when the host is idle. Leave admission, wake and job completion
    // entirely to the existing class status and USB writer.
    const samsung_status_t *s=result.samsung;
    unsigned seconds=30;
    if (s) {
        bool transient=!strcmp(s->name,"Printing") || !strcmp(s->name,"Warmingup");
        bool sleep=!strcmp(s->name,"PowerSave") || !strcmp(s->name,"MicroPowerSave");
        if (transient) seconds=2;
        else if (s->level || output_recent()) seconds=3;
        else seconds=sleep?15:10;
    }
    pthread_mutex_lock(&lock);
    bool release=last.busy && manual;
    bool changed=last.busy && s && (!last.samsung || memcmp(last.raw,result.raw,4));
    if (last.busy) {
        last=result;
        sampled=true;
        queued=manual=false;
        next_sample=result.measured_us+seconds*1000000LL;
    }
    pthread_mutex_unlock(&lock);
    if (changed) USB_EVENT("samsung",(result.raw[0]<<8)|result.raw[1],
                           (result.raw[2]<<8)|result.raw[3]);
    if (release) job_maintenance(false);
}
