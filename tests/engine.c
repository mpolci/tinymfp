#include "engine.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void row(uint8_t *p,uint32_t id,uint8_t code)
{
    p[0]=id>>24;p[1]=id>>16;p[2]=id>>8;p[3]=id;p[4]=code;
}
static void table(unsigned top,uint8_t code,int64_t t,bool ready)
{
    uint8_t bytes[75]={0};
    for (unsigned i=0;i<15 && top>i;i++) row(bytes+i*5,top-i,i?2:code);
    engine_result(bytes,75,t,ready?t-1:0);
}
static void start(unsigned base,unsigned delta)
{
    engine_reset();
    assert(engine_due(0,0,0,0,false));
    table(base,base?2:0,100,true);
    assert(!engine_due(200,0,0,0,false));
    assert(engine_due(1000,delta,delta==2,1,true));
}
static void check(int code,const char *label)
{
    engine_view_t v=engine_view();
    assert(v.code==code && v.phase && !strcmp(v.phase,label));
}
int main(void)
{
    start(11,2);
    table(12,2,2000,true);
    assert(!engine_view().phase);
    table(13,8,1000000,false);
    check(8,"Preparing Samsung");
    assert(!engine_due(1300000,2,1,1,true));
    assert(engine_due(2100000,2,1,1,true));
    table(13,1,2110000,false);
    check(1,"Printing");
    table(13,2,3200000,false);
    check(2,"Waiting for Samsung");
    table(13,2,4300000,true);
    check(2,"Samsung job completed");
    assert(!engine_due(5400000,2,1,1,true));
    char json[160];
    engine_json(json,sizeof(json),1);
    assert(strstr(json,"\"id\":13,") && strstr(json,"Samsung job completed"));
    engine_json(json,sizeof(json),2);
    assert(!strcmp(json,"null"));
    start(13,1);
    table(14,1,5000,false);table(14,2,2000000,true);
    check(2,"Waiting for Samsung");
    table(14,2,3100000,true);
    check(2,"Samsung job completed");
    start(13,1);table(13,2,2000,true);
    assert(engine_due(2000000,2,0,2,true));
    table(14,1,2001000,false);table(14,2,4000000,true);table(14,2,5100000,true);
    assert(!engine_view().phase);
    start(13,1);table(14,1,5000,false);engine_expire(91000000);
    check(-1,"Outcome unconfirmed");
    start(13,1);
    table(14,2,5000,true);
    check(-1,"Outcome unconfirmed");
    start(13,1);
    table(15,1,5000,false);table(15,2,1000000,true);
    check(-1,"Outcome unconfirmed");
    start(13,1);
    table(14,1,5000,false);table(15,2,1000000,true);
    check(-1,"Outcome unconfirmed");
    start(13,2);
    table(13,2,5000,true);
    assert(!engine_due(91000000,2,1,1,true));
    check(-1,"Outcome unconfirmed");
    start(13,1);table(14,3,2000,false);check(3,"Canceled by Samsung");
    start(13,1);engine_result(NULL,0,5000,false);check(-1,"Outcome unconfirmed");
    start(13,1);table(14,1,5000,false);engine_reset();assert(!engine_view().phase);
    start(13,1);table(14,1,5000,false);assert(!engine_due(5000000,1,0,2,false));
    check(-1,"Outcome unconfirmed");
    start(0,1);table(1,1,5000,false);table(1,2,1000000,true);
    table(1,2,2100000,true);check(2,"Samsung job completed");
    puts("Samsung job correlation: wake, direct, empty history, stale, cancel, gap, timeout and unplug OK");
}
