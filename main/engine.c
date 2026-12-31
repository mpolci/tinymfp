#include "ui_language.h"
#include "engine.h"
#include "usb_trace.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>

// The printer assigns its own sequence numbers, including a zero-page wake.
// Never use these observations to accept, repeat or cancel an IPP job.
static struct {
    bool initialized,baseline,watch,printing;
    uint32_t newest,job,target;
    unsigned sends,wakes,advance;
    int64_t next,deadline,first_end;
} track;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static engine_view_t view;

engine_view_t engine_view(void)
{
    pthread_mutex_lock(&lock);
    engine_view_t result=view;
    pthread_mutex_unlock(&lock);
    return result;
}

void engine_json(char *buf,size_t cap,uint32_t job)
{
    engine_view_t v=engine_view();
    if (!v.phase || v.job!=job) { snprintf(buf,cap,"null"); return; }
    snprintf(buf,cap,"{\"job\":%u,\"id\":%u,\"code\":%d,\"phase\":\"%s\"}",
             (unsigned)v.job,(unsigned)v.id,v.code,v.phase);
}

static void publish(int code,const char *phase)
{
    pthread_mutex_lock(&lock);
    if (phase && (view.job!=track.job || view.code!=code || view.phase!=phase))
        USB_EVENT("engine",track.target,code);
    view=(engine_view_t){track.job,track.target,code,phase};
    pthread_mutex_unlock(&lock);
}

void engine_reset(void)
{
    memset(&track,0,sizeof(track));
    publish(-1,NULL);
}

static void uncertain(void)
{
    if (!track.target) track.baseline=false;
    track.watch=false;
    publish(-1,UI("Outcome unconfirmed", "Esito non confermato"));
}

void engine_expire(int64_t now)
{
    if (track.watch && now>=track.deadline) uncertain();
}

bool engine_due(int64_t now,unsigned sends,unsigned wakes,uint32_t job,bool sent)
{
    if (!track.initialized) {
        track.initialized=true;
        track.sends=sends;
        track.wakes=wakes;
        track.job=job;
        return true; // Establish a baseline; no attribution on connection.
    }
    if (track.sends!=sends) {
        // A late table entry may belong to a previous, still unmatched send.
        if (track.watch && !track.target) track.baseline=false;
        unsigned delta=sends-track.sends;
        bool one=delta==1 && wakes==track.wakes;
        bool with_wake=delta==2 && wakes==track.wakes+1;
        track.watch=sent && job!=track.job && track.baseline && (one || with_wake)
                    && track.newest<=UINT32_MAX-delta;
        track.advance=delta;
        track.sends=sends;
        track.wakes=wakes;
        track.job=job;
        track.printing=false;
        track.first_end=0;
        track.target=0;
        track.deadline=now+90000000;
        publish(-1,NULL);
        return true;
    }
    if (track.watch && (now>=track.deadline || job!=track.job || !sent))
        uncertain();
    return track.watch && now>=track.next;
}

static uint32_t id_at(const uint8_t *p)
{
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}

void engine_result(const uint8_t *data,unsigned bytes,int64_t now,int64_t ready_at)
{
    if (!data || bytes!=75 || !memcmp(data,"NOTSPPR",7)) {
        track.baseline=false;
        if (track.watch) uncertain();
        return;
    }
    uint32_t id=id_at(data);
    unsigned code=data[4];
    uint32_t old=track.newest;
    bool valid=id!=UINT32_MAX && ((id==0 && code==0) || (id && code>0 && code<=8));
    track.baseline=valid && (code==0 || code==2 || code==3 || code==4);
    track.newest=id;
    if (!track.watch) return;
    track.next=now+900000;
    if (!valid || now>=track.deadline) { uncertain(); return; }
    if (!track.target) {
        // Require an exact shift of the previous head, and the intervening
        // completed wake if there were two writes. Never match an old 2.
        if (id==old) return;
        if (track.advance==2 && id==old+1 && id_at(data+5)==old) {
            track.newest=old;
            return; // only the wake is visible so far
        }
        if (id!=old+track.advance || id_at(data+5*track.advance)!=old ||
            (track.advance==2 && (id_at(data+5)!=old+1 || data[9]!=2))) {
            uncertain();
            return;
        }
        track.target=id;
    }
    if (id!=track.target) { uncertain(); return; }
    if (track.first_end && code!=2) { uncertain(); return; }
    switch (code) {
        case 8: case 5:
            publish(code,UI("Preparing Samsung", "Preparazione Samsung"));
            break;
        case 1:
            track.printing=true;
            publish(code,UI("Printing", "Stampa in corso"));
            break;
        case 2:
            if (!track.printing) { uncertain(); return; }
            if (!track.first_end) track.first_end=now;
            if (ready_at>track.first_end && ready_at<=now && now-ready_at<4000000) {
                track.watch=false;
                publish(code,UI("Samsung job completed", "Fine lavoro Samsung"));
            } else publish(code,UI("Waiting for Samsung", "Attesa Samsung"));
            break;
        case 3:
            track.watch=false;
            publish(code,UI("Canceled by Samsung", "Annullato da Samsung"));
            break;
        default: uncertain(); break;
    }
}
