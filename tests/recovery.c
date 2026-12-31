// Exercise the IPP state machine at link loss without a radio or printer.
#include <assert.h>
#include <stdio.h>
#include "recovery.h"
#include "../main/ipp.c"

int64_t test_seconds;
static unsigned sends;
int printer_port_status(void) { return PORT_READY; }
void print_received(const print_info_t *p) { (void)p; }
bool usb_prepare(const spool_t *s) { return !s->simulate; }

static bool write_fake(void *arg,const uint8_t *bytes,size_t n,bool last)
{
    (void)arg; (void)bytes;
    assert(n==(last?1:8192));
    if (!sends++) job_network_lost(); // past the commit point
    return true;
}
bool usb_print(spool_t *s) { return spool_write(s,write_fake,NULL); }

int main(void)
{
    for (unsigned i=0;i<200;i++) {
        assert(retry_station(true,10000000LL*i,30000000));
        assert(retry_station(false,10000000LL*i,30000000)==(i<3));
        assert(retry_delay_ms(true,i)==(i<3?1000:i<6?3000:10000));
    }
    output_detected((printer_port_t){.address=3,.endpoint=2});
    assert(job_maintenance(true));
    assert(!job_panel_mode(true,0) && job_maintenance(false));
    assert(!job_panel_mode(true,1));
    assert(job_panel_mode(true,0) && output_mode()==PAPER_AUTO);
    assert(!job_panel_mode(true,0));
    view.state=5;
    assert(!job_panel_mode(false,0) && output_mode()==PAPER_AUTO);
    view.state=0;
    assert(job_panel_mode(false,0) && output_mode()==PAPER_PAUSED);
    assert(!job_panel_mode(false,0));
    assert(job_set_mode(PAPER_ONCE) && !job_panel_mode(true,0));
    assert(job_set_mode(PAPER_PAUSED));
    assert(job_sample(1) && !job_panel_mode(true,0));
    assert(job_sample(0) && !sends);
    assert(job_sample(SAMPLE_PAIR));
    job_network_lost();
    assert(output_mode()==PAPER_PAUSED);
    assert(job_sample(1));
    job_network_lost();
    assert(output_mode()==PAPER_PAUSED);
    assert(job_set_mode(PAPER_ONCE));
    job_network_lost();
    assert(output_mode()==PAPER_PAUSED);
    assert(job_set_mode(PAPER_AUTO));
    job_network_lost();
    assert(output_mode()==PAPER_AUTO); // established idle automatic session
    view=(job_view_t){.state=3,.cancelable=true};
    job_network_lost();
    assert(view.state==8 && output_mode()==PAPER_PAUSED && !sends);
    assert(job_set_mode(PAPER_AUTO));
    view=(job_view_t){.state=5,.cancelable=true};
    canceled=interrupted=false;
    spool_t s;
    uint8_t data[8193]={0};
    output_begin(&s);
    assert(output_bytes(&s,data,sizeof(data)));
    s.allow_send=allow_send;
    job_network_lost();
    assert(canceled && interrupted && !view.cancelable);
    assert(!output_finish(&s,true) && !sends && output_mode()==PAPER_PAUSED);
    view.state=8;
    assert(job_set_mode(PAPER_AUTO));
    view=(job_view_t){.state=5,.cancelable=true};
    canceled=interrupted=false;
    output_begin(&s);
    assert(output_bytes(&s,data,sizeof(data)));
    s.allow_send=allow_send;
    assert(output_finish(&s,true) && sends==2 && !interrupted);
    assert(output_mode()==PAPER_PAUSED);
    view.state=9;
    assert(job_set_mode(PAPER_AUTO));
    job_network_lost();
    assert(output_mode()==PAPER_PAUSED); // transfer only just finished
    test_seconds+=121;
    assert(job_set_mode(PAPER_AUTO));
    view=(job_view_t){.simulate=true,.state=5,.cancelable=true};
    job_network_lost();
    assert(canceled && interrupted && output_mode()==PAPER_AUTO && sends==2);
    puts("Retry/backoff, stale permits, interrupted IPP, committed USB and replay guard OK");
}
