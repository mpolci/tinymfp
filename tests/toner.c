#include "toner.h"
#include "device_status.h"
#include <assert.h>
#include <stdio.h>

static int64_t now;
static bool locked, automatic, recent;
static bool active;
bool job_usb_idle(void) { return !locked && !active; }
static unsigned sends;
static int port=PORT_AMBIGUOUS;
int64_t esp_timer_get_time(void) { return now; }
bool job_maintenance(bool on)
{
    if (on && (locked || automatic)) return false;
    assert(locked!=on);
    locked=on;
    return true;
}
bool output_recent(void) { return recent; }
unsigned printer_sends(void) { return sends; }
int printer_port_status(void) { return port; }
static void check(const uint8_t *reply, unsigned n, bool valid)
{
    assert(toner_request() && locked);
    assert(!toner_request() && toner_view().busy);
    assert(toner_queued() && !toner_queued());
    toner_complete(NULL,reply,n);
    toner_view_t t=toner_view();
    assert(!locked && !t.busy && t.valid==valid && t.bytes==n);
    if (valid) assert(!memcmp(t.raw,reply,8));
}

int main(void)
{
    static const samsung_status_t rows[]={
#include "samsung_rows.inc"
    };
    unsigned verified=0;
    for (unsigned i=0;i<88;i++) {
        const samsung_status_t *row=&rows[i];
        uint32_t v=row->value;
        uint8_t test[8]={v>>24,v>>16,v>>8,v,33,45,77,0};
        check(test,8,row->show_toner);
        const samsung_status_t *s=toner_view().samsung;
        assert(s && !strcmp(row->name,s->name) && !strcmp(row->code,s->code));
        if (s->verified) verified++;
        if (!row->show_toner) assert(!strcmp(toner_view().state,"hidden"));
        v^=(~row->mask & 0x800000ffU);
        assert(samsung_decode((uint8_t[]){v>>24,v>>16,v>>8,v})==s);
        test[6]=255;
        check(test,8,false);
        assert(toner_view().samsung==s);
    }
    assert(verified==6);
    const samsung_status_t *tray=samsung_decode((uint8_t[]){4,3,2,2});
    const samsung_status_t *door=samsung_decode((uint8_t[]){4,8,3,1});
    assert(tray->verified && !strcmp(tray->label,"Check paper and tray"));
    assert(door->verified && !strcmp(door->label,"Cover open"));
    assert(!samsung_decode((uint8_t[]){4,8,3,0})->verified);
    assert(!samsung_decode((uint8_t[]){255,255,255,255}));
    assert(!samsung_decode((uint8_t[]){0,0,0,0}));
    assert(!strcmp(samsung_decode((uint8_t[]){4,8,3,99})->name,"Unknown"));
    assert(!strcmp(samsung_decode((uint8_t[]){4,1,1,255})->name,"Unknown"));
    toner_disconnect();
    uint8_t sample[256]={1,1,3,255,36,89,89,89};
    assert(!toner_view().valid);
    automatic=true;
    assert(!toner_request());
    active=true;
    assert(!toner_background());
    active=false;
    assert(toner_background() && !locked);
    assert(!toner_background());
    automatic=false;
    assert(!toner_request() && !locked);
    toner_complete(NULL,sample,8);
    assert(toner_view().valid && !toner_background());
    now+=14999999;
    assert(!toner_background());
    now++;
    assert(toner_background() && toner_view().valid && !toner_view().busy);
    toner_complete(NULL,sample,8);
    sends++;
    recent=true;
    active=true;
    assert(!toner_background() && !toner_view().valid);
    active=false;
    assert(toner_background());
    toner_complete(NULL,(uint8_t[]){1,1,4,255,24,24,24,24},8);
    now+=1999999;
    assert(!toner_background());
    now++;
    assert(toner_background());
    toner_complete(NULL,sample,8);
    recent=false;
    port=PORT_STANDBY_OR_FAULT;
    assert(!toner_background());
    now+=3000000;
    assert(toner_background());
    toner_complete(NULL,sample,8);
    port=PORT_READY;
    toner_refresh();
    assert(toner_background());
    toner_complete("timeout",NULL,0);
    assert(!toner_background());
    assert(!toner_view().samsung);
    now+=30000000;
    assert(toner_background());
    toner_complete(NULL,sample,8);
    now+=35000001;
    assert(!toner_view().samsung && !toner_view().valid);
    toner_disconnect();
    assert(toner_background());
    toner_disconnect();
    port=PORT_MISSING;
    assert(!toner_request() && !locked && !toner_background());
    port=PORT_AMBIGUOUS;
    recent=true;
    check(sample,8,true);
    recent=false;
    check(sample,8,true);
    sends++;
    assert(!toner_view().valid);
    check((uint8_t[]){1,2,3,4,0,17,99,100},8,true);
    check(sample,255,true);
    check(sample,256,false);
    for (unsigned n=0;n<8;n++) check(sample,n,false);
    for (int i=4;i<8;i++) {
        sample[i]=101;
        check(sample,8,false);
        sample[i]=0;
    }
    check(sample,8,true);
    memset(sample,0,4);
    check(sample,8,false);
    memset(sample,255,4);
    check(sample,8,false);
    assert(toner_request());
    assert(!toner_background());
    now+=3000000;
    assert(!toner_queued());
    toner_expire();
    assert(!locked && !strcmp(toner_view().state,"timeout"));
    assert(toner_request() && toner_queued());
    toner_complete("usb_error",sample,8);
    assert(!toner_view().valid && !locked);
    assert(toner_request() && toner_queued());
    toner_disconnect();
    assert(!locked && !toner_view().valid);
    toner_complete(NULL,sample,8);
    assert(!strcmp(toner_view().state,"offline"));
    puts("Toner: queue, transfer limits, disconnect, late result and KCMY OK");
}
