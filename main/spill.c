// The first 12 MiB remain in RAM. The file starts with a small reservation
// for the bytes displaced from RAM when the PJL prefix is inserted.
#include "spill.h"
#include <stdlib.h>
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "card_probe.h"
#include "esp_heap_caps.h"
#include "esp_rom_crc.h"
#include "esp_random.h"
#include "ff.h"
#define CHECKSUM esp_rom_crc32_le
#define ALLOC(n) heap_caps_calloc(1,n,MALLOC_CAP_8BIT|MALLOC_CAP_SPIRAM)
#else
#include <zlib.h>
#define CHECKSUM crc32
#define ALLOC(n) calloc(1,n)
#endif

enum { CHUNK=8192, RESERVE=256 };
struct spill {
#ifdef ESP_PLATFORM
    FIL file;
    char path[20];
#else
    FILE *file;
#endif
    size_t pending,raw,offset;
    uint32_t raw_crc;
    bool sealed;
    uint32_t checks[(JOB_LIMIT-SPOOL_LIMIT)/CHUNK];
    uint8_t buffer[CHUNK];
};

static atomic_uint verified_bytes,verified_jobs,cleanup_errors;
unsigned spill_verified_bytes(void) { return verified_bytes; }
unsigned spill_verified_jobs(void) { return verified_jobs; }
unsigned spill_cleanup_errors(void) { return cleanup_errors; }

static bool write_exact(spill_t *s,const uint8_t *p,size_t n)
{
#ifdef ESP_PLATFORM
    UINT count=0;
    return f_write(&s->file,p,n,&count)==FR_OK && count==n;
#else
    return fwrite(p,1,n,s->file)==n;
#endif
}

static bool seek_file(spill_t *s,size_t pos)
{
#ifdef ESP_PLATFORM
    return f_lseek(&s->file,pos)==FR_OK && f_tell(&s->file)==pos;
#else
    return fseek(s->file,(long)pos,SEEK_SET)==0;
#endif
}

static bool read_exact(spill_t *s,size_t n)
{
#ifdef ESP_PLATFORM
    UINT count=0;
    return f_read(&s->file,s->buffer,n,&count)==FR_OK && count==n;
#else
    return fread(s->buffer,1,n,s->file)==n;
#endif
}

spill_t *spill_create(void)
{
    spill_t *s=ALLOC(sizeof(*s));
    if (!s) return NULL;
#ifdef ESP_PLATFORM
    int drive=card_drive();
    if (drive<0 || drive>9) { free(s); return NULL; }
    snprintf(s->path,sizeof(s->path),"%d:/C%07X.TMP",drive,(unsigned)(esp_random()&0xfffffff));
    if (f_open(&s->file,s->path,FA_CREATE_NEW|FA_WRITE|FA_READ)!=FR_OK) {
        free(s);
        return NULL;
    }
#else
    s->file=tmpfile();
    if (!s->file) { free(s); return NULL; }
#endif
    s->pending=RESERVE;
    return s;
}

bool spill_append(spill_t *s,const uint8_t *p,size_t n)
{
    if (s->sealed || n>JOB_LIMIT-SPOOL_LIMIT-s->raw) return false;
    s->raw_crc=CHECKSUM(s->raw_crc,p,n);
    s->raw+=n;
    while (n) {
        size_t m=CHUNK-s->pending;
        if (m>n) m=n;
        memcpy(s->buffer+s->pending,p,m);
        s->pending+=m;
        p+=m;
        n-=m;
        if (s->pending==CHUNK) {
            if (!write_exact(s,s->buffer,CHUNK)) return false;
            s->pending=0;
        }
    }
    return true;
}

bool spill_seal(spill_t *s,const uint8_t *carry,size_t n,uint32_t *crc)
{
    if (s->sealed || !n || n>RESERVE || n>JOB_LIMIT-SPOOL_LIMIT-s->raw) return false;
    s->offset=RESERVE-n;
    if ((s->pending && !write_exact(s,s->buffer,s->pending)) ||
        !seek_file(s,s->offset) || !write_exact(s,carry,n)) return false;
#ifdef ESP_PLATFORM
    if (f_sync(&s->file)!=FR_OK || f_size(&s->file)!=RESERVE+s->raw) return false;
#else
    if (fflush(s->file)) return false;
#endif
    if (!seek_file(s,s->offset)) return false;
    size_t remaining=s->raw+n;
    uint32_t raw=0;
    for (unsigned i=0;remaining;i++) {
        size_t m=remaining<CHUNK?remaining:CHUNK;
        if (!read_exact(s,m) || (!i && memcmp(s->buffer,carry,n))) return false;
        size_t skip=i?0:n;
        raw=CHECKSUM(raw,s->buffer+skip,m-skip);
        s->checks[i]=CHECKSUM(0,s->buffer,m);
        *crc=CHECKSUM(*crc,s->buffer,m);
        remaining-=m;
    }
    if (raw!=s->raw_crc) return false;
    s->sealed=true;
    verified_bytes=s->raw+n;
    ++verified_jobs;
    return true;
}

bool spill_replay(spill_t *s,packet_writer_t writer,void *arg)
{
    if (!s->sealed || !seek_file(s,s->offset)) return false;
    size_t remaining=s->raw+RESERVE-s->offset;
    for (unsigned i=0;remaining;i++) {
        size_t m=remaining<CHUNK?remaining:CHUNK;
        if (!read_exact(s,m) || CHECKSUM(0,s->buffer,m)!=s->checks[i] ||
            !writer(arg,s->buffer,m,m==remaining)) return false;
        remaining-=m;
    }
    return true;
}

bool spill_close(spill_t *s)
{
#ifdef ESP_PLATFORM
    bool ok=f_close(&s->file)==FR_OK && f_unlink(s->path)==FR_OK;
#else
    bool ok=fclose(s->file)==0;
#endif
    if (!ok) ++cleanup_errors;
    free(s);
    return ok;
}
