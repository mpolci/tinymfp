// SPDX-License-Identifier: GPL-2.0-or-later
// CLP-365 model 3, A4, simplex, normal paper. Reference: foo2qpdl
// (Rick Richardson et al., foo2zjs 20200505dfsg0). Stream one band at a time.
#include "qpdl.h"
#include "band.h"
#include "measure.h"
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

enum { ROW_BYTES=1216, VISIBLE_BYTES=1203, LEFT=144, TOP=100, BOTTOM=6916,
       STRIPES=54, LAST_LINES=32, C=0, M=1, Y=2, K=3 };
typedef struct {
    uint8_t *data;
    size_t size;
    bool raw;
} stripe_t;
typedef uint8_t plane_t[128][ROW_BYTES];
struct qpdl {
    band_t band;
    plane_t bitmap[4];
    // Emit cyan as it arrives, retain M/Y/K until their turn.
    stripe_t deferred[3][STRIPES];
    uint8_t white[2][64];
    size_t white_len[2], saved;
    qpdl_stats_t stats;
    qpdl_sink_t sink;
    void *arg;
    unsigned height, dpi, src_y, y, stripe, channels;
    bool started, color_job, chromatic, sent_header, memory_error;
    chart_t chart;
};

// Ordered 8x8 thresholds on the 600 dpi grid. Each full dot uses both bits.
static const uint8_t bayer[8][8]={
    {0,48,12,60,3,51,15,63},{32,16,44,28,35,19,47,31},
    {8,56,4,52,11,59,7,55},{40,24,36,20,43,27,39,23},
    {2,50,14,62,1,49,13,61},{34,18,46,30,33,17,45,29},
    {10,58,6,54,9,57,5,53},{42,26,38,22,41,25,37,21}
};

static bool emit(qpdl_t *q,const void *p,size_t n)
{
    if (n>UINT32_MAX-q->stats.bytes || (q->sink && !q->sink(q->arg,p,n))) return false;
    q->stats.bytes+=n;
    return true;
}

static void big32(uint8_t *p,uint32_t v)
{
    p[0]=v>>24; p[1]=v>>16; p[2]=v>>8; p[3]=v;
}

qpdl_t *qpdl_new(qpdl_sink_t sink,void *arg)
{
#ifdef ESP_PLATFORM
    qpdl_t *q=heap_caps_aligned_calloc(16,1,sizeof(*q),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    qpdl_t *q=calloc(1,sizeof(*q));
#endif
    if (q) {
        q->sink=sink; q->arg=arg;
        q->stats.work_bytes=sizeof(*q);
    }
    return q;
}

static void release_page(qpdl_t *q)
{
    for (unsigned i=0;i<3;i++) for (unsigned j=0;j<STRIPES;j++) {
        free(q->deferred[i][j].data);
        q->deferred[i][j]=(stripe_t){0};
    }
    q->saved=0;
}

bool qpdl_out_of_memory(const qpdl_t *q)
{
    return q->memory_error;
}

void qpdl_delete(qpdl_t *q)
{
    if (q) release_page(q);
    free(q);
}

void qpdl_calibration(qpdl_t *q,chart_t chart)
{
    if (q && !q->started) q->chart=chart;
}

bool qpdl_start(qpdl_t *q,unsigned width,unsigned height,unsigned dpi,unsigned channels)
{
    if (!q || q->height || (dpi!=300 && dpi!=600) || (channels!=1 && channels!=3)) return false;
    if (q->chart && (q->started || width!=4960 || height!=7015 || dpi!=600 || channels!=3))
        return false;
    unsigned scale=600/dpi;
    if (width<4958/scale || width>4964/scale || height<7012/scale || height>7020/scale) return false;
    // macOS may choose Gray or RGB independently on each page. Select
    // the PJL mode only once we have seen the whole document.
    q->color_job |= channels==3;
    q->started=true;
    q->sent_header=q->chromatic=false; q->height=height; q->dpi=dpi; q->src_y=q->y=q->stripe=0; q->channels=channels;
    static const uint8_t header[32]={0,6,0,1,2,9,0xb0,0x0d,0xb4,1,0,0,0,0,5,2,6,0x13,0,0,0,0x23,0x15};
    return emit(q,header,sizeof(header));
}

static bool write_band(qpdl_t *q,unsigned plane,unsigned stripe,const uint8_t *encoded,size_t size)
{
    if (!q->sent_header) {
        uint8_t bih[25]={0x14};
        memcpy(bih+1,encoded,20);
        bih[23]=1;
        bih[24]=65+ROW_BYTES/32;
        if (!emit(q,bih,sizeof(bih))) return false;
        q->sent_header=true;
    }
    const uint8_t *data=encoded+20;
    size_t len=size-20;
    uint8_t record[12]={12,stripe,ROW_BYTES>>8,ROW_BYTES&255,0,128,plane+1,0x15};
    big32(record+8,len+4);
    uint32_t sum=0;
    for (size_t i=0;i<len;i++) sum+=data[i];
    uint8_t footer[4];
    big32(footer,sum);
    ++q->stats.bands;
    return emit(q,record,sizeof(record)) && emit(q,data,len) && emit(q,footer,4);
}

static bool white_band(qpdl_t *q,unsigned plane,unsigned index)
{
    unsigned last=index==STRIPES-1;
    return write_band(q,plane,index,q->white[last],q->white_len[last]);
}

static bool save_plane(qpdl_t *q,unsigned plane,unsigned lines)
{
    stripe_t *s=&q->deferred[plane-1][q->stripe];
    // Incompressible data never costs more than its original bitmap.
    s->raw=q->band.length>lines*ROW_BYTES;
    s->size=s->raw ? lines*ROW_BYTES : q->band.length;
#ifdef ESP_PLATFORM
    if (heap_caps_get_free_size(MALLOC_CAP_SPIRAM)>=2*1024*1024+s->size)
        s->data=heap_caps_malloc(s->size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    s->data=malloc(s->size);
#endif
    if (!s->data) { q->memory_error=true; return false; }
    memcpy(s->data,s->raw?q->bitmap[plane][0]:q->band.encoded,s->size);
    q->saved+=s->size;
    if (sizeof(*q)+q->saved>q->stats.work_bytes) q->stats.work_bytes=sizeof(*q)+q->saved;
    return true;
}

static bool compress_plane(qpdl_t *q,uint8_t *raw,unsigned width,unsigned lines)
{
    uint64_t t=micros();
    bool ok=band_encode(&q->band,raw,width,lines);
    q->stats.jbig_us+=micros()-t;
    return ok;
}

static bool flush_band(qpdl_t *q,unsigned lines)
{
    unsigned last=q->stripe==STRIPES-1;
    bool has[4]={false};
    for (unsigned p=q->channels==1?K:C;p<=K;p++) {
        uint8_t *raw=(uint8_t*)q->bitmap[p];
        has[p]=raw[0] || memcmp(raw,raw+1,lines*ROW_BYTES-1);
        if (!has[p] && !q->white_len[last]) {
            if (!compress_plane(q,raw,ROW_BYTES*8,lines) || q->band.length>sizeof(q->white[last])) return false;
            q->white_len[last]=q->band.length;
            memcpy(q->white[last],q->band.encoded,q->band.length);
        }
    }
    // A completely neutral RGB page uses only K, like foo2qpdl. Once
    // chromatic ink appears, prepend any skipped all-white cyan stripes.
    if (!q->chromatic && (has[C] || has[M] || has[Y])) {
        q->chromatic=true;
        for (unsigned i=0;i<q->stripe;i++) if (!white_band(q,C,i)) return false;
    }
    for (unsigned p=q->channels==1?K:C;p<=K;p++) {
        if (p==C && !q->chromatic) continue;
        bool direct=q->channels==1 || p==C;
        if (!has[p]) {
            if (direct && !white_band(q,p,q->stripe)) return false;
            continue;
        }
        if (!compress_plane(q,q->bitmap[p][0],ROW_BYTES*8,lines)) return false;
        if (direct) {
            if (!write_band(q,p,q->stripe,q->band.encoded,q->band.length)) return false;
        } else if (!save_plane(q,p,lines)) return false;
    }
    ++q->stripe;
#ifdef ESP_PLATFORM
    vTaskDelay(1);
#endif
    return true;
}

// K screen E from tests/screens.py: two 45-degree clusters on an 8x8
// tile. Each entry is the first 8-bit K density that inks that dot.
// The chart rounds 10% to 26, whereas CUPS emits 25 for 90% white.
// The dot at (4,5) lights at either level so both reproduce the chart.
static const uint8_t black_threshold[8][8]={
    { 97, 30, 40,106,218,178,170,194},
    { 23,  2,  7, 49,154,250,226,130},
    { 88, 18, 12, 59,162,234,242,186},
    {122, 78, 69,114,202,138,146,210},
    {222,182,174,198,102, 35, 45,110},
    {158,254,230,134, 25,  4, 10, 54},
    {166,238,246,190, 92, 20, 15, 64},
    {206,142,150,214,126, 83, 73,118}
};

// Only the synthetic A4 calibration pages mix variants. Their 600 dpi
// columns are 240..1679, 1760..3199 and 3280..4719 in page coordinates.
static inline unsigned column(unsigned x)
{
    return x<1720?0:x<3240?1:2;
}

enum { SEP_A, SEP_B, SEP_C, SEP_D, SEP_V1, SEP_V2, SEP_E };

static inline unsigned test_variant(chart_t chart,unsigned x,unsigned y)
{
    unsigned col=column(x);
    if (chart==CHART_ABC) return col;
    if (chart==CHART_DED) {
        // Swap sides on the second tile row and on the detail strip.
        bool swapped=(y>=4504 && y<4744) || (y>=5984 && y<6400);
        return (col==1)!=swapped?SEP_E:SEP_D;
    }
    // Rotate positions for the second and third rows of tiles. The
    // bottom detail uses the same D base in all three columns.
    static const uint8_t order[3][3]={
        {SEP_B,SEP_D,SEP_C},{SEP_C,SEP_B,SEP_D},{SEP_D,SEP_C,SEP_B}
    };
    if (y>=5984 && y<6400) return SEP_D+col;
    unsigned row=y>=4504 && y<4744?1:y>=5040 && y<5280?2:0;
    return order[row][col];
}

static inline void separate_rgb(const uint8_t *v,unsigned variant,unsigned *light,
                                   unsigned *cyan,unsigned *magenta,unsigned *yellow)
{
    unsigned hi=*light;
    unsigned lo=v[0]<v[1]?v[0]:v[1];
    if (lo>v[2]) lo=v[2];
    if (hi==lo) return; // all neutrals stay in K, including pure black
    if (variant>=SEP_C) {
        // D preserves B up to K=48 and limits the slope of black removal.
        unsigned k=255-hi;
        unsigned available=variant==SEP_C?k:(k>48?k-48:0);
        unsigned by_black=(3*available+2)/5;
        unsigned by_chroma=(2*(hi-lo)+1)/3;
        *light+=by_black<by_chroma?by_black:by_chroma;
    }
    unsigned span=*light;
    *cyan=((span-v[0])*255+span/2)/span;
    *magenta=((span-v[1])*255+span/2)/span;
    *yellow=((span-v[2])*255+span/2)/span;
    if (variant==SEP_E && v[1]>v[0] && v[1]>v[2]) {
        // Trade M for Y only where green dominates. Keep K and the total
        // pre-screening coverage fixed. Zero correction at the hue boundary.
        unsigned shift=v[1]-(v[0]>v[2]?v[0]:v[2]);
        if (shift>*magenta) shift=*magenta;
        if (shift>255-*yellow) shift=255-*yellow;
        *magenta-=shift;
        *yellow+=shift;
    } else if (variant>=SEP_V1 && v[0]>v[1] && v[2]>v[1]) {
        // In violet hues, trade yellow for cyan at constant M,K
        // and constant total input density. Fade out at the hue boundaries.
        unsigned purple=(v[0]<v[2]?v[0]:v[2])-v[1];
        unsigned shift;
        if (variant==SEP_E) {
            // 1/8 in deep shadows, smoothly rising to 3/8 at max RGB 160.
            unsigned ramp=hi<=64?0:hi>=160?96:hi-64;
            shift=(purple*(48+ramp)+192)/384;
        } else shift=(purple*(variant-SEP_D)+2)/4;
        if (shift>*yellow) shift=*yellow;
        if (shift>255-*cyan) shift=255-*cyan;
        *cyan+=shift;
        *yellow-=shift;
    }
}

// Remove the common component of C, M and Y into K. Keep the original
// phase-shifted Bayer screens for the three chromatic planes.
static void screen(qpdl_t *q,unsigned row,const uint8_t *pixels,unsigned shift)
{
    const unsigned y=q->y&7;
    bool rgb=q->channels==3;
    uint8_t *c=q->bitmap[C][row],*m=q->bitmap[M][row],*yellow=q->bitmap[Y][row],*black=q->bitmap[K][row];
    for (unsigned b=0;b<VISIBLE_BYTES;b++) {
        // Identical neighboring 8-dot cells have identical screen phases.
        // Compare only complete cells, including at the cropped right edge.
        if (b>=2 && !(b&1) && b+1<VISIBLE_BYTES &&
            (!q->chart || column(LEFT/2+b*4)==column(LEFT/2+b*4-8))) {
            unsigned bytes=(16u>>shift)*q->channels;
            const uint8_t *cell=pixels+((LEFT+b*8)>>shift)*q->channels;
            if (cell[0]==cell[-(int)bytes] && !memcmp(cell,cell-bytes,bytes)) {
                for (unsigned p=rgb?C:K;p<=K;p++) {
                    uint8_t *dst=q->bitmap[p][row]+b;
                    dst[0]=dst[-2]; dst[1]=dst[-1];
                }
                ++b;
                continue;
            }
        }
        unsigned cyan=0,mag=0,ylw=0,k=0;
        // QPDL BITSPERPIXEL=2. A threshold per bit left highlights
        // encoded as 01 or 10 depending on the screen phase.
        for (unsigned dot=0;dot<4;dot++) {
            unsigned x=(LEFT+b*8+2*dot)>>shift, mask=0xc0u>>(2*dot);
            unsigned j=(b%2)*4+dot;
            unsigned light;
            if (rgb) {
                const uint8_t *v=pixels+3*x;
                light=v[0]>v[1]?v[0]:v[1];
                if (light<v[2]) light=v[2];
                unsigned dc=light-v[0],dm=light-v[1],dy=light-v[2];
                unsigned variant=q->chart?test_variant(q->chart,x,q->y):SEP_E;
                if (variant!=SEP_A) separate_rgb(v,variant,&light,&dc,&dm,&dy);
                if (dc>4u*bayer[(y+2)&7][j]+1u) cyan|=mask;
                if (dm>4u*bayer[y][(j+3)&7]+1u) mag|=mask;
                if (dy>4u*bayer[(y+5)&7][(j+5)&7]+1u) ylw|=mask;
            } else light=pixels[x];
            if (255u-light>=black_threshold[y][j]) k|=mask;
        }
        if (rgb) { c[b]=cyan; m[b]=mag; yellow[b]=ylw; }
        black[b]=k;
    }
}

bool qpdl_row(qpdl_t *q,const uint8_t *pixels,unsigned repeats)
{
    if (!q || !pixels || !q->height || !repeats || repeats>q->height-q->src_y) return false;
    q->src_y+=repeats;
    unsigned scale=600/q->dpi;
    unsigned rendered=0;
    bool white=pixels[0]==255 && !memcmp(pixels,pixels+1,(4884/scale)*q->channels-1);
    for (unsigned i=0;i<repeats*scale;i++,q->y++) {
        if (q->y<TOP || q->y>=BOTTOM) continue;
        unsigned row=(q->y-TOP)%128;
        if (white || (rendered>=8 && (q->chart==CHART_NONE || q->chart==CHART_ABC))) {
            for (unsigned p=q->channels==1?K:C;p<=K;p++) {
                uint8_t *dst=q->bitmap[p][row];
                if (white) memset(dst,0,VISIBLE_BYTES);
                else memcpy(dst,q->bitmap[p][(row+120)%128],VISIBLE_BYTES);
            }
        } else screen(q,row,pixels,scale==1?1:2);
        // Padding stays zero from calloc. All rows overwrite 1203 bytes.
        ++rendered;
        if ((row==127 || q->y==BOTTOM-1) && !flush_band(q,row+1)) return false;
    }
    return true;
}

bool qpdl_end_page(qpdl_t *q)
{
    static const uint8_t end[]={0x14,0x10,0x16,4,0x0f,0,0,0,1,0,1};
    if (!q || !q->height || q->src_y!=q->height || q->stripe!=STRIPES) return false;
    if (q->channels==3) {
        for (unsigned p=q->chromatic?M:K;p<=K;p++) {
            for (unsigned i=0;i<STRIPES;i++) {
                stripe_t *s=&q->deferred[p-1][i];
                if (!s->data) {
                    if (!white_band(q,p,i)) return false;
                } else if (s->raw) {
                    unsigned lines=i==STRIPES-1?LAST_LINES:128;
                    if (!compress_plane(q,s->data,ROW_BYTES*8,lines) ||
                        !write_band(q,p,i,q->band.encoded,q->band.length)) return false;
                } else if (!write_band(q,p,i,s->data,s->size)) return false;
            }
        }
        release_page(q);
    }
    q->height=0;
    return emit(q,end,sizeof(end));
}

// No persistent SERVICEDATE setting. The caller prefixes this string to
// the already encoded page records and computes the CRC in wire order.
#define JOB_PREFIX "\033%-12345X@PJL SET USERNAME=\"Unknown\"\r\n" \
    "@PJL SET JOBNAME=\"<stdin>\"\r\n@PJL SET COLORMODE="
#define JOB_OPTIONS "\r\n@PJL SET RESOLUTION=600\r\n@PJL SET BITSPERPIXEL=2\r\n" \
    "@PJL SET PAPERTYPE = NORMAL\r\n@PJL ENTER LANGUAGE = QPDL\r\n"

bool qpdl_finish(qpdl_t *q,qpdl_stats_t *result,const char **header)
{
    static const char end[]="\x09\033%-12345X";
    if (!q || !q->started || q->height || !emit(q,end,sizeof(end)-1)) return false;
    *header=q->color_job?JOB_PREFIX "COLOR" JOB_OPTIONS:JOB_PREFIX "MONO" JOB_OPTIONS;
    *result=q->stats;
    result->bytes+=strlen(*header);
    return true;
}
