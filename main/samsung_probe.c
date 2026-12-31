#include "samsung_probe.h"
#include <stdio.h>
#include <string.h>

static int find(const uint8_t *p,unsigned n,const char *s)
{
    size_t size=strlen(s);
    for (unsigned i=0;i+size<=n;i++) if (!memcmp(p+i,s,size)) return (int)i;
    return -1;
}

static bool capability(const uint8_t *p,unsigned n,const char *token)
{
    int start=find(p,n,"CMD:");
    if (start<0) return false;
    unsigned first=(unsigned)start+4;
    for (unsigned i=first;i<n;i++) {
        if (p[i]!=',' && p[i]!=';' && p[i]!=0) continue;
        if (i-first==strlen(token) && !memcmp(p+first,token,i-first)) return true;
        if (p[i]!=',') break;
        first=i+1;
    }
    return false;
}

bool samsung_supports_counts(const uint8_t *data,unsigned bytes)
{
    return capability(data,bytes,"ACC") || capability(data,bytes,"ACB");
}
bool samsung_supports_ampv(const uint8_t *data,unsigned bytes)
{
    return capability(data,bytes,"AMPV");
}

bool samsung_supports_version(const uint8_t *data,unsigned bytes)
{
    return capability(data,bytes,"FWV") && find(data,bytes,"MFG:Samsung;")>=0;
}

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
}

// Never return free-form printer text, serial numbers or document contents.
int samsung_report(char *dst,size_t cap,unsigned request,const uint8_t *data,
                   unsigned bytes,const char *error,int64_t stamp)
{
    size_t off=0;
#define APPEND(...) do { int n=snprintf(dst+off,cap-off,__VA_ARGS__); \
    if (n<0 || (size_t)n>=cap-off) return -1; \
    off+=(size_t)n; } while (0)
    if (!samsung_length(request)) return -1;
    APPEND("{\"request\":%u,\"bytes\":%u,\"us\":%lld,",request,bytes,(long long)stamp);
    if (!error && (!data || !bytes || bytes>samsung_length(request))) error="length";
    if (!error && bytes>=7 && !memcmp(data,"NOTSPPR",7)) error="unsupported";
    if (!error && request==0x05) {
        if (bytes<75) error="short";
        else {
            APPEND("\"jobs\":[");
            for (unsigned i=0;i<15;i++) {
                const uint8_t *p=data+5*i;
                uint32_t id=be32(p);
                APPEND("%s[%u,%u]",i?",":"",(unsigned)id,(unsigned)p[4]);
            }
            APPEND("],");
        }
    }
    if (!error && request==0xac) {
        if (bytes!=8) error="short";
        else APPEND("\"boot_count\":%u,\"change_count\":%u,",(unsigned)be32(data),(unsigned)be32(data+4));
    }
    if (!error && (request==0xe0 || request==0x100)) {
        APPEND("\"acc\":%d,\"acb\":%d,\"mps\":%d,\"fwv\":%d,\"samsung\":%d,\"ampv\":%d,",
               capability(data,bytes,"ACC"),capability(data,bytes,"ACB"),capability(data,bytes,"MPS"),
               capability(data,bytes,"FWV"),find(data,bytes,"MFG:Samsung;")>=0,capability(data,bytes,"AMPV"));
    }
    if (!error && request==0x56) {
        error="format";
        const char *main="Main Firmware Version@";
        int pos=find(data,bytes,main);
        unsigned begin=pos<0?0:(unsigned)pos+strlen(main);
        for (unsigned i=begin;i+3<bytes && data[i] && (pos<0 || data[i]!=';');i++) {
            if ((data[i]!='V' && data[i]!='v') || data[i+1]<'0' || data[i+1]>'9') continue;
            unsigned end=i+1,dots=0;
            while (end<bytes && end-i<24) {
                if (data[end]=='.') ++dots;
                else if (data[end]<'0' || data[end]>'9') break;
                end++;
            }
            if (dots>=2 && data[end-1]!='.') {
                APPEND("\"version\":\"%.*s\",",(int)(end-i),(const char*)data+i);
                error=NULL;
                break;
            }
        }
    }
    APPEND("\"result\":\"%s\"}",error?error:"ok");
#undef APPEND
    return (int)off;
}
