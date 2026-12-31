// Exhaust the input cube using the same fixed-point separation as the device.
// No files, network access or USB. Include the implementation for its static helpers.
#include <assert.h>
#include <stdio.h>
#include "../main/qpdl.c"

static void separate(const uint8_t rgb[3],unsigned high,unsigned mode,unsigned out[4])
{
    for(int i=0;i<3;i++) out[i]=high-rgb[i];
    separate_rgb(rgb,mode,&high,out,out+1,out+2);
    out[3]=255-high;
}

int main(void)
{
    unsigned greens=0,purples=0;
    for(unsigned r=0;r<256;r++) for(unsigned g=0;g<256;g++) for(unsigned b=0;b<256;b++) {
        unsigned high=r>g?r:g;
        if(b>high) high=b;
        uint8_t rgb[]={r,g,b};
        unsigned d[4],e[4];
        separate(rgb,high,SEP_D,d);
        separate(rgb,high,SEP_E,e);
        for(int i=0;i<4;i++) assert(e[i]<=255);
        assert(e[K]==d[K]);
        assert(e[C]+e[M]+e[Y]==d[C]+d[M]+d[Y]);
        if(g>r && g>b) {
            assert(e[C]==d[C] && e[M]<=d[M] && e[Y]>=d[Y]);
            greens+=e[Y]>d[Y];
        } else if (r>g && b>g) {
            assert(e[M]==d[M] && e[C]>=d[C] && e[Y]<=d[Y]);
            unsigned v1[4],v2[4];
            separate(rgb,high,SEP_V1,v1);
            separate(rgb,high,SEP_V2,v2);
            assert(e[C]<=v2[C]);
            if (high>=112) assert(e[C]>=v1[C]);
            else assert(e[C]<=v1[C]);
            purples+=e[C]>d[C];
        } else assert(!memcmp(d,e,sizeof(d)));
        if (r==g && g==b) assert(!e[C] && !e[M] && !e[Y] && e[K]==255-r);
    }
    printf("E: 16777216 RGB triples OK, %u green and %u magenta/violet changes\n",greens,purples);
}
