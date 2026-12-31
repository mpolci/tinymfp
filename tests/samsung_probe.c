#include "samsung_probe.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    char out[512];
    uint8_t bytes[255]={0x12,0x34,0x56,0x78,1,0xff,0xff,0xff,0xff,2};
    assert(!samsung_request('X') && samsung_length(samsung_request('J'))==255);
    assert(samsung_report(out,512,5,bytes,75,NULL,123)>0 && strstr(out,"[305419896,1],[4294967295,2]"));
    assert(samsung_report(out,512,5,bytes,74,NULL,123)>0 && strstr(out,"short") && !strstr(out,"jobs"));
    assert(samsung_report(out,512,5,NULL,0,"timeout",123)>0 && strstr(out,"timeout"));
    assert(samsung_report(out,512,0xac,bytes,8,NULL,123)>0 && strstr(out,"305419896"));
    assert(samsung_report(out,512,0xac,(const uint8_t*)"NOTSPPRT",8,NULL,123)>0 && strstr(out,"unsupported"));
    assert(samsung_report(out,512,0xac,bytes,7,NULL,123)>0 && strstr(out,"short"));
    const uint8_t id[]="MFG:Samsung;CMD:FWV,MPS,ACC,AMPV;SERN:private";
    assert(samsung_supports_version(id,sizeof(id)) && samsung_supports_counts(id,sizeof(id)));
    assert(samsung_report(out,512,0xe0,id,sizeof(id),NULL,123)>0 && strstr(out,"\"acc\":1") &&
        strstr(out,"\"ampv\":1") && !strstr(out,"private"));
    const uint8_t xid[]="MFG:Samsung;CMD:NOAMPV,NOACC,NOFWV;SERN:AMPVFWV";
    assert(!samsung_supports_version(xid,sizeof(xid)) && !samsung_supports_counts(xid,sizeof(xid)));
    assert(samsung_report(out,512,0xe0,xid,sizeof(xid),NULL,123)>0 && strstr(out,"\"ampv\":0"));
    const uint8_t fw[]="Other@V1.23.45;Main Firmware Version@V3.00.02.07 ;private";
    assert(samsung_report(out,512,0x56,fw,sizeof(fw),NULL,123)>0 && strstr(out,"V3.00.02.07") && !strstr(out,"private"));
    assert(samsung_report(out,8,5,bytes,75,NULL,123)<0);
    assert(samsung_report(out,512,0x99,bytes,8,NULL,123)<0);
    puts("Samsung read-only report: bounds, byte order, filtering, versions and unsupported replies OK");
}
