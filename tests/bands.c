// Compare the specialized encoder against the unmodified JBIG-KIT library.
#include "band.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "jbig/jbig.h"

static band_t fast;
static unsigned char pixels[128*1216],reference[512*1024];
static size_t size;
static void capture(unsigned char *p,size_t n,void *arg)
{
    (void)arg;
    assert(size+n<=sizeof(reference));
    memcpy(reference+size,p,n);
    size+=n;
}
int main(void)
{
    for (unsigned i=0;i<48;i++) {
        unsigned height=i%3==0?32:i%3==1?128:i+1;
        for (size_t j=0;j<sizeof(pixels);j++)
            pixels[j]=i==0?0:i==1?255:i==2?0xaa:rand()%((i%8)+1)?0:rand()&255;
        assert(band_encode(&fast,pixels,9728,height));
        struct jbg_enc_state enc;
        unsigned char *p=pixels;
        size=0;
        jbg_enc_init(&enc,9728,height,1,&p,capture,NULL);
        jbg_enc_options(&enc,0,JBG_DELAY_AT|JBG_LRLTWO,height,0,0);
        jbg_enc_out(&enc);
        jbg_enc_free(&enc);
        assert(size==fast.length && !memcmp(fast.encoded,reference,size));
    }
    puts("48 JBIG stripes OK");
}
