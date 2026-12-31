#include "usb_trace.h"
#include <stdio.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
static portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
#define LOCK() portENTER_CRITICAL(&mux)
#define UNLOCK() portEXIT_CRITICAL(&mux)
#else
extern int64_t esp_timer_get_time(void);
#define LOCK() ((void)0)
#define UNLOCK() ((void)0)
#endif

enum { EVENTS=96, ROWS=24 };
typedef struct {
    int64_t us;
    const char *name;
    unsigned generation;
    int a,b;
} event_t;
typedef struct {
    printer_port_t port;
    unsigned count;
    bool truncated;
    // descriptor type, interface, alt, protocol, endpoint, transfer type, wMaxPacketSize
    struct { unsigned char type,iface,alt,protocol,ep,transfer; uint16_t max; } rows[ROWS];
} layout_t;
typedef struct {
    layout_t layout;
    unsigned generation,total;
    event_t events[EVENTS];
} log_t;
static log_t logbook;

// Called with the lock held. Names are firmware literals.
static void record(const char *name,int a,int b)
{
    logbook.events[logbook.total++%EVENTS]=(event_t){
        esp_timer_get_time(),name,logbook.generation,a,b};
}

void trace_event(const char *name,int a,int b)
{
    LOCK();
    record(name,a,b);
    UNLOCK();
}

void trace_device(printer_port_t port,const uint8_t *cfg,size_t size)
{
    layout_t l;
    memset(&l,0,sizeof(l));
    l.port=port;
    const uint8_t *iface=NULL;
    if (cfg && size>=9 && cfg[0]==9 && cfg[1]==2 && size==cfg[2]+256u*cfg[3]) {
        for (size_t i=9;i<size;) {
            const uint8_t *d=cfg+i;
            if (size-i<2 || d[0]<2 || d[0]>size-i ||
                (d[1]==4 && d[0]<9) || (d[1]==5 && d[0]<7)) {
                l.truncated=true;
                break;
            }
            if (d[1]==4) iface=d[5]==7 && d[6]==1?d:NULL;
            if (iface && (d[1]==4 || d[1]==5)) {
                if (l.count==ROWS) { l.truncated=true; break; }
                unsigned j=l.count++;
                l.rows[j].type=d[1];
                l.rows[j].iface=iface[2];
                l.rows[j].alt=iface[3];
                l.rows[j].protocol=iface[7];
                if (d[1]==5) {
                    l.rows[j].ep=d[2];
                    l.rows[j].transfer=d[3]&3;
                    l.rows[j].max=d[4]+256u*d[5];
                }
            }
            i+=d[0];
        }
    } else if (cfg || port.address) l.truncated=true;
    LOCK();
    if (memcmp(&l,&logbook.layout,sizeof(l))) {
        logbook.layout=l;
        ++logbook.generation;
        record(port.address?"device":"removed",port.address,port.endpoint);
    }
    UNLOCK();
}

// Single HTTPS server task. Do all formatting outside the critical section.
size_t trace_json(char *buf,size_t capacity,unsigned boot)
{
    static log_t snapshot;
    LOCK();
    snapshot=logbook;
    UNLOCK();
    size_t n=0;
#define ADD(...) do { int z=snprintf(buf+n,capacity-n,__VA_ARGS__); \
    if (z<0 || (size_t)z>=capacity-n) return 0; \
    n+=(size_t)z; } while (0)
    const layout_t *l=&snapshot.layout;
    ADD("{\"boot\":%u,\"generation\":%u,\"address\":%u,\"interface\":%u,\"out\":%u,"
        "\"truncated\":%s,\"layout\":[",boot,snapshot.generation,l->port.address,
        l->port.interface,l->port.endpoint,l->truncated?"true":"false");
    for (unsigned i=0;i<l->count;i++) {
        ADD("%s[%u,%u,%u,%u,%u,%u,%u]",i?",":"",l->rows[i].type,l->rows[i].iface,
            l->rows[i].alt,l->rows[i].protocol,l->rows[i].ep,l->rows[i].transfer,l->rows[i].max);
    }
    unsigned start=snapshot.total>EVENTS?snapshot.total-EVENTS:0;
    ADD("],\"dropped\":%u,\"events\":[",start);
    for (unsigned i=start;i<snapshot.total;i++) {
        const event_t *e=&snapshot.events[i%EVENTS];
        ADD("%s[%u,%lld,%u,\"%s\",%d,%d]",i==start?"":",",i+1,(long long)e->us,
            e->generation,e->name,e->a,e->b);
    }
    ADD("]}");
#undef ADD
    return n;
}
