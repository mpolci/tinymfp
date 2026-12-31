#include "usb_print.h"
#include "device_status.h"
#include "wake.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int64_t test_seconds;
static int64_t clock_us;
static unsigned signals,documents,reads;
static int initial,after;
static bool fail,remove_printer,transient;
static const uint8_t document[]={1,2,3,4};
static const printer_port_t device={.address=3,.endpoint=2};

int64_t now_us(void) { return clock_us; }
void pause_probe(void) { clock_us+=250000; }
int read_fresh_port(void)
{
    clock_us+=1000000;
    if (reads++==0) return initial;
    if (transient && reads==5) return PORT_AMBIGUOUS;
    if (remove_printer) {
        output_detected((printer_port_t){0});
        output_detected(device);
    }
    return after;
}
static bool packet(void *arg,const uint8_t *p,size_t n,bool last)
{
    (void)arg;
    assert(last);
    if (n==sizeof(document)) {
        assert(!memcmp(p,document,n));
        documents++;
    } else {
        static const char expected[]="\033%-12345X@PJL ENTER LANGUAGE = QPDL\r\n\x09\033%-12345X";
        assert(n==sizeof(expected)-1 && !memcmp(p,expected,n));
        signals++;
    }
    return !fail;
}
bool usb_print(spool_t *s) { return spool_write(s,packet,NULL); }

static void check(int from,int to,bool valid,bool simulate,unsigned wakes,unsigned printed)
{
    for (int pass=0;pass<2;pass++) {
        test_seconds+=180;  // independent standby cycles
        initial=from; after=to; reads=signals=documents=0;
        spool_t s={.simulate=simulate};
        assert(output_mode_set(pass?PAPER_AUTO:PAPER_ONCE));
        if (!simulate) output_begin(&s);
        assert(output_bytes(&s,document,sizeof(document)));
        bool ok=output_finish(&s,valid);
        assert(ok==(simulate?valid:printed!=0));
        assert(signals==wakes && documents==printed);
        if (!valid || simulate) assert(!reads);
        if (wakes && printed) {
            assert(wake_first_ready()==1000);
            assert(wake_elapsed()>=wake_first_ready()+(transient?11000:6000));
        }
        if (!wakes && printed) assert(reads==1 && wake_elapsed()==0);
        assert(output_mode()==(simulate?(pass?PAPER_AUTO:PAPER_ONCE):
               pass && (printed || !valid)?PAPER_AUTO:PAPER_PAUSED));
        assert(output_arm(false));
    }
}
int main(void)
{
    output_detected(device);
    check(0x18,0x18,true,false,0,1);
    check(0x90,0x18,true,false,1,1);
    check(0x98,0x18,true,false,1,1);
    transient=true;
    check(0x98,0x18,true,false,1,1);
    transient=false;
    check(0x98,0x98,true,false,1,0);
    check(0x90,0x38,true,false,1,0);
    check(0x90,PORT_MISSING,true,false,1,0);
    check(PORT_UNKNOWN,0x18,true,false,0,0);
    check(0x38,0x18,true,false,0,0);
    check(0x90,0x18,false,false,0,0);
    check(0x90,0x18,true,true,0,0);
    fail=true;
    check(0x90,0x18,true,false,1,0);
    fail=false; remove_printer=true;
    check(0x90,0x18,true,false,1,0);
    puts("Wake before USB: 26 scenarios OK");
}
