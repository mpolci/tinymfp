// Use the Mac's CUPS implementation as an independent Apple Raster encoder.
#include <cups/cups.h>
#include <cups/raster.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <unistd.h>
int main(int argc,char **argv)
{
    assert(argc==4 || argc==5);
    const char *pattern=argc==5?argv[4]:"";
    int dpi=atoi(argv[2]), pages=atoi(argv[3]);
    cups_raster_t *r=cupsRasterOpen(STDOUT_FILENO, CUPS_RASTER_WRITE_APPLE);
    cups_page_header2_t h={0};
    assert(r && cupsRasterInitPWGHeader(&h,pwgMediaForPWG("iso_a4_210x297mm"),argv[1],dpi,dpi,"one-sided",NULL));
    h.cupsInteger[0]=pages;
    unsigned char *line=malloc(h.cupsBytesPerLine);
    for(int p=0;p<pages;p++) {
        assert(cupsRasterWriteHeader2(r,&h));
        for(unsigned y=0;y<h.cupsHeight;y++) {
            memset(line,255,h.cupsBytesPerLine);
            if(y>=150 && y<450) {
                for(unsigned x=0;x<900;x++) line[x+150]=(x+y+p)%251;
            }
            if(h.cupsBitsPerPixel==24 && y>h.cupsHeight-130 && y<h.cupsHeight-45) {
                for(unsigned x=250;x<800;x++) line[3*x+(x/100)%3]=0;
            }
            if (!strcmp(pattern,"neutral") || !strcmp(pattern,"late")) {
                memset(line,255,h.cupsBytesPerLine);
                if (y>=1100 && y<1700)
                    for(unsigned x=250;x<2000;x++) memset(line+x*3,(x/14)%256,3);
                if (!strcmp(pattern,"late") && y>h.cupsHeight-130)
                    for(unsigned x=300;x<4600;x++) line[x*3]=0;
            }
            assert(cupsRasterWritePixels(r,line,h.cupsBytesPerLine)==h.cupsBytesPerLine);
        }
    }
    free(line);
    cupsRasterClose(r);
}
