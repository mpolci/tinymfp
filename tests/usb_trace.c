#include "usb_trace.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int64_t esp_timer_get_time(void)
{
    static int64_t us=5000000000;
    return ++us;
}

int main(void)
{
    uint8_t cfg[]={9,2,64,0,2,1,0,128,50, 9,4,0,0,2,7,1,2,0,
        7,5,0x83,2,0,2,0, 7,5,2,2,0,2,0, 9,4,0,1,1,7,1,1,0,
        7,5,4,2,64,0,0, 9,4,1,0,1,8,6,80,0, 7,5,0x85,2,64,0,0};
    printer_port_t p={.address=3,.endpoint=2};
    char buf[12288];
    trace_device(p,cfg,sizeof(cfg));
    trace_device(p,cfg,sizeof(cfg));
    assert(!trace_json(buf,32,1));
    assert(trace_json(buf,sizeof(buf),1));
    assert(strstr(buf,"[5,0,0,2,131,2,512]") && strstr(buf,"[5,0,0,2,2,2,512]"));
    assert(strstr(buf,"[5,0,1,1,4,2,64]") && !strstr(buf,"133,2,64"));
    assert(strstr(buf,"[1,5000000001,1,\"device\",3,2]]"));
    cfg[32]=0;
    trace_device(p,cfg,sizeof(cfg));
    assert(trace_json(buf,sizeof(buf),2) && strstr(buf,"\"truncated\":true"));
    cfg[32]=9;
    for (unsigned i=0;i<sizeof(cfg);i++) {
        cfg[2]=i;
        trace_device(p,cfg,i);
    }
    cfg[2]=sizeof(cfg);
    trace_device((printer_port_t){0},NULL,0);
    trace_device(p,cfg,sizeof(cfg));
    for (int i=0;i<112;i++) trace_event("port",i,152);
    trace_event("probe_timeout",112,0);
    trace_event("late",112,0);
    assert(trace_json(buf,sizeof(buf),3));
    assert(strstr(buf,"\"port\",18,152]") && !strstr(buf,"\"port\",17,152]"));
    assert(strstr(buf,"\"probe_timeout\",112,0]") && strstr(buf,"\"late\",112,0]"));
    puts("USB trace and truncation OK");
}
