#include "ipp.h"
#include "usb_print.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <signal.h>
#include <pthread.h>
#include <stdint.h>
#include "device_status.h"
#ifdef TEST_CONSECUTIVE
#include "wake.h"
static int64_t mock_clock;
static unsigned polls;
int64_t now_us(void) { return mock_clock; }
void pause_probe(void) { mock_clock+=250000; usleep(10000); }
int read_fresh_port(void)
{
    mock_clock+=1000000;
    return output_recent() && ++polls%12!=0?PORT_AMBIGUOUS:PORT_READY;
}
#endif

static int mock_status=PORT_UNKNOWN;
int printer_port_status(void) { return mock_status; }
static void *serve(void *arg)
{
    int fd=(int)(intptr_t)arg;
    ipp_serve(fd);
    close(fd);
    return NULL;
}
#include <netinet/in.h>
#include <sys/socket.h>
#include <assert.h>

void print_received(const print_info_t *p)
{
    printf("%u %u %u %u %u %u\n",p->pages,p->width,p->height,p->dpi,p->bits,p->bytes);
    fflush(stdout);
}
static const char *capture;
int main(int argc,char **argv)
{
    signal(SIGPIPE,SIG_IGN);
    if (argc==3 || argc==4) mock_status=(int)strtol(argv[2],NULL,0);
    if (argc>=2 && argc<=4) {
        capture=argv[1];
        output_detected((printer_port_t){.address=3,.interface=0,.endpoint=2});
    }
#if defined(TEST_DED)
    if (capture) assert(job_sample(SAMPLE_DED));
#elif defined(TEST_BDC)
    if (capture) assert(job_sample(SAMPLE_BDC));
#elif defined(TEST_ABC)
    if (capture) assert(job_sample(SAMPLE_ABC));
#elif defined(TEST_SAMPLE_PAIR)
    if (capture) assert(job_sample(SAMPLE_PAIR));
#else
    if (capture && argc!=4) assert(output_mode_set(PAPER_AUTO));
#endif
    struct sockaddr_in addr={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    int s=socket(AF_INET,SOCK_STREAM,0);
    assert(s>=0 && !bind(s,(struct sockaddr*)&addr,sizeof(addr)) && !listen(s,4));
    socklen_t len=sizeof(addr);
    assert(!getsockname(s,(struct sockaddr*)&addr,&len));
    printf("%u\n",ntohs(addr.sin_port)); fflush(stdout);
    for (;;) {
        int fd=accept(s,NULL,NULL);
        assert(fd>=0);
        pthread_t thread;
        assert(!pthread_create(&thread,NULL,serve,(void *)(intptr_t)fd));
        pthread_detach(thread);
    }
}

int64_t test_seconds;
static bool write_packet(void *arg,const uint8_t *bytes,size_t n,bool last)
{
    (void)last;
    return fwrite(bytes,1,n,arg)==n;
}
#ifndef TEST_CONSECUTIVE
bool usb_prepare(const spool_t *s) { return s->target.endpoint && !s->simulate; }
#endif
bool usb_print(spool_t *s)
{
    assert(capture);
#ifdef TEST_CONSECUTIVE
    assert(s->size!=47);
#endif
    FILE *f=fopen(capture,"wb");
    assert(f);
    bool ok=spool_write(s,write_packet,f);
    return fclose(f)==0 && ok;
}
