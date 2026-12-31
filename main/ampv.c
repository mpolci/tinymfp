#include "ampv.h"
#include <string.h>

bool ampv_command(uint8_t dst[16],unsigned step)
{
    if (step!=1 && step!=2) return false;
    const uint8_t cmd[16]={0x1b,0x91,0,0,0,0,0,6,0,0,0,step,0,0,0,0};
    memcpy(dst,cmd,16);
    return true;
}

unsigned ampv_length(const uint8_t header[16])
{
    unsigned n=((unsigned)header[12]<<24)|((unsigned)header[13]<<16)|
               ((unsigned)header[14]<<8)|header[15];
    return n<=AMPV_MAX?n:0;
}

// Bounded extraction of two scalar fields only. No XML entities, free text,
// identifiers, or raw response data are passed to HTTP or diagnostic logs.
static const uint8_t *locate(const uint8_t *p,const uint8_t *end,const char *s)
{
    size_t n=strlen(s);
    while ((size_t)(end-p)>=n) {
        if (!memcmp(p,s,n)) return p;
        p++;
    }
    return NULL;
}
static bool space(uint8_t c) { return c==' ' || c=='\r' || c=='\n' || c=='\t'; }
static bool decimal(const uint8_t *p,const uint8_t *end,const char *open,
                    const char *close,unsigned *out)
{
    p=locate(p,end,open);
    if (!p) return false;
    p+=strlen(open);
    if (locate(p,end,open)) return false;
    while (p<end && space(*p)) p++;
    unsigned n=0,digits=0;
    while (p<end && *p>='0' && *p<='9') {
        unsigned d=*p++-'0';
        if (++digits>10 || n>(UINT32_MAX-d)/10) return false;
        n=10*n+d;
    }
    while (p<end && space(*p)) p++;
    if (!digits || (size_t)(end-p)<strlen(close) || memcmp(p,close,strlen(close))) return false;
    *out=n;
    return true;
}
bool ampv_parse(ampv_reply_t *r,const uint8_t *p,size_t n)
{
    if (!p || !n || n>AMPV_MAX) return false;
    const uint8_t *end=p+n,*root=locate(p,end,"<AMPV>");
    if (!root || locate(p,end,"<!")) return false;
    const uint8_t *stop=locate(root,end,"</AMPV>");
    if (!stop) return false;
    const uint8_t *count=locate(root,stop,"<Count>");
    const uint8_t *limit=count?locate(count,stop,"</Count>"):NULL;
    unsigned mono,color;
    if (!limit || !decimal(count,limit,"<DevTotalMonoCount>","</DevTotalMonoCount>",&mono)
        || !decimal(count,limit,"<DevTotalColorCount>","</DevTotalColorCount>",&color)) return false;
    r->mono=mono;
    r->color=color;
    return true;
}
