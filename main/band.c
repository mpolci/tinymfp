// SPDX-License-Identifier: GPL-2.0-or-later
// CLP-365 uses fixed-size, single-stripe LRLTWO with no adaptive moves.
// Use the original JBIG-KIT arithmetic coder and probability tables directly.
#include "band.h"
#include "jbig/jbig_ar.c"

static void collect(int value,void *arg)
{
    band_t *b=arg;
    if (b->length<sizeof(b->encoded)) b->encoded[b->length++]=(uint8_t)value;
    else b->overflow=true;
}

// While the symbol is the MPS and no renormalization is needed, the
// interval shrinks linearly. Stop before any probability state change.
static inline void white_run(struct jbg_arenc_state *s,unsigned bits)
{
    while (bits) {
        if (s->st[0]<128) {
            unsigned step=lsztab[s->st[0]];
            unsigned available=s->a-0x8000;
            if (bits*step<=available) { s->a-=bits*step; return; }
            unsigned n=available/step;
            s->a-=n*step;
            bits-=n;
        }
        arith_encode(s,0,0);
        --bits;
    }
}

bool band_encode(band_t *b,uint8_t *bitmap,unsigned width,unsigned height)
{
    if (!height || height>128 || width!=9728) return false;
    const unsigned stride=width/8;
    const uint8_t header[20]={0,0,1,0,0,0,38,0,0,0,0,height,0,0,0,height,0,0,0,64};
    b->length=0;
    b->overflow=false;
    for (unsigned i=0;i<20;i++) collect(header[i],b);
    struct jbg_arenc_state encoder={.byte_out=collect,.file=b};
    arith_encode_init(&encoder,0);
    for (unsigned y=0;y<height;y++) {
        const uint8_t *line=bitmap+y*stride,*above=y?line-stride:NULL;
        unsigned prev=above?(unsigned)above[0]<<8:0, cur=0;
        unsigned zeros=0;
        for (unsigned j=0;j<stride;j++) {
            cur=((cur&15)<<8)|line[j];
            if (above && j+1<stride) prev|=above[j+1];
            if (!(cur|prev)) {
                zeros+=8;
                continue;
            }
            if (zeros) { white_run(&encoder,zeros); zeros=0; }
            for (unsigned k=0;k<8;k++) {
                unsigned cx=((prev>>(9-k))&0x3f0)|((cur>>(8-k))&15);
                unsigned bit=(cur>>(7-k))&1;
                unsigned state=encoder.st[cx], lsz=lsztab[state&127];
                if ((state>>7)==bit && encoder.a>=0x8000+lsz)
                    encoder.a-=lsz;
                else arith_encode(&encoder,cx,bit);
            }
            prev=(prev&0x7ff)<<8;
        }
        if (zeros) white_run(&encoder,zeros);
    }
    arith_encode_flush(&encoder);
    while (b->length>20 && !b->encoded[b->length-1]) --b->length;
    if (b->encoded[b->length-1]==0xff) collect(0,b);
    collect(0xff,b);
    collect(2,b);
    return !b->overflow;
}
