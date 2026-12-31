// Exercise the real spooling code on temporary files without any USB device.
#include "spill.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>
static bool absent,full,read_error;
static size_t test_write(const void *p,size_t width,size_t n,FILE *f)
{
    return fwrite(p,width,n-(full && n),f);
}
static size_t test_read(void *p,size_t width,size_t n,FILE *f)
{
    return fread(p,width,n-(read_error && n),f);
}
static FILE *test_file(void) { return absent?NULL:tmpfile(); }
#define tmpfile test_file
#define fwrite test_write
#define fread test_read
#include "../main/spill.c"

int64_t test_seconds;
static uint8_t *input;
static char prefix[257];
static size_t pos,total;
static bool refused;
bool usb_prepare(const spool_t *s) { return s->target.endpoint && !s->simulate; }

static bool packet(void *arg,const uint8_t *p,size_t n,bool last)
{
    size_t h=strlen(prefix);
    assert(n && n<=8192 && (last || n==8192));
    assert(last==(pos+n==total));
    if (!pos) {
        assert(!memcmp(p,prefix,h));
        p+=h;
        pos+=h;
        n-=h;
    }
    assert(!memcmp(p,input+pos-h,n));
    pos+=n;
    return true;
}
bool usb_print(spool_t *s)
{
    bool ok=spool_write(s,packet,NULL);
    if (!ok) refused=true;
    return ok;
}

static void check(size_t bytes,size_t header,bool corrupt)
{
    memset(prefix,'P',header);
    prefix[header]=0;
    total=bytes+header;
    pos=0;
    refused=false;
    spool_t s;
    assert(output_arm(true));
    output_begin(&s);
    unsigned count=spill_verified_jobs();
    for (size_t i=0;i<bytes;) {
        size_t n=bytes-i<7687?bytes-i:7687;
        assert(output_bytes(&s,input+i,n));
        i+=n;
    }
    uint32_t crc;
    assert(output_prefix(&s,prefix,&crc) && s.size==total);
    assert(crc==crc32(crc32(0,(const uint8_t*)prefix,header),input,(unsigned)bytes));
    assert((s.spill!=NULL)==(total>SPOOL_LIMIT));
    assert(spill_verified_jobs()==count+(s.spill!=NULL));
    if (s.spill) assert(spill_verified_bytes()==total-SPOOL_LIMIT);
    if (corrupt) {
        assert(seek_file(s.spill,s.spill->offset));
        uint8_t bad=(uint8_t)(input[SPOOL_LIMIT-header]^1);
        assert(write_exact(s.spill,&bad,1));
    }
    assert(output_finish(&s,true)==!corrupt);
    assert(pos==(corrupt?SPOOL_LIMIT:total) && refused==corrupt && !s.spill);
}

int main(void)
{
    output_detected((printer_port_t){.address=3,.endpoint=2});
    input=malloc(JOB_LIMIT);
    assert(input);
    for (size_t i=0;i<JOB_LIMIT;i++) input[i]=(i*103+i/93)%251;
    for (int j=-1;j<=1;j++) {
        check(SPOOL_LIMIT-199+j,199,false);
        check(SPOOL_LIMIT+j,199,false);
        check(SPOOL_LIMIT+8192-199+j,199,false);
    }
    check(SPOOL_LIMIT+908437,199,false);
    check(JOB_LIMIT-256,256,false);
    check(SPOOL_LIMIT+50000,1,true);
    spool_t s={.simulate=true};
    assert(!output_bytes(&s,input,JOB_LIMIT+1) && s.too_large && !s.head);
    s=(spool_t){.simulate=true};
    assert(output_bytes(&s,input,SPOOL_LIMIT+8192));
    assert(!output_finish(&s,false) && !s.spill && !s.head);
    s=(spool_t){.simulate=true,.sample=1};
    assert(!output_bytes(&s,input,SPOOL_LIMIT+1) && s.too_large && !s.spill);
    s=(spool_t){.simulate=true};
    assert(output_bytes(&s,input,SPOOL_LIMIT+20000));
    assert(seek_file(s.spill,RESERVE));
    uint8_t b=input[SPOOL_LIMIT]^1;
    assert(write_exact(s.spill,&b,1));
    uint32_t checksum;
    assert(!output_prefix(&s,"XYZ",&checksum) && s.storage_error);
    assert(!output_finish(&s,false) && !s.spill);
    full=true;
    s=(spool_t){.simulate=true};
    assert(!output_bytes(&s,input,SPOOL_LIMIT+CHUNK) && s.storage_error);
    assert(!output_finish(&s,false) && !s.spill);
    full=false;
    read_error=true;
    s=(spool_t){.simulate=true};
    assert(output_bytes(&s,input,SPOOL_LIMIT+CHUNK));
    assert(!output_prefix(&s,"XYZ",&checksum) && s.storage_error);
    assert(!output_finish(&s,false) && !s.spill);
    read_error=false;
    absent=true;
    s=(spool_t){.simulate=true};
    assert(!output_bytes(&s,input,SPOOL_LIMIT+1) && s.storage_error);
    assert(!output_finish(&s,false) && !s.head && !s.spill);
    check(SPOOL_LIMIT-199,199,false);
    assert(!spill_cleanup_errors());
    free(input);
    puts("Spill: RAM boundaries, CRC, USB order, corruption, cancel and 64 MiB OK");
}
