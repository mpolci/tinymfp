// Device firmware keeps its expected DATA PID across host-side releases.
// Test a one-packet wake, a document and the following job. No hardware.
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "usb_print.h"
#define ESP_OK 0
#define ESP_ERR_TIMEOUT 1
#define USB_TRANSFER_FLAG_ZERO_PACK 1
#define USB_TRANSFER_STATUS_COMPLETED 0
#define USB_TRANSFER_STATUS_CANCELED 3
#define USB_HOST_CLIENT_EVENT_DEV_GONE 1
#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY 9999
#define pdMS_TO_TICKS(t) (t)
#define ESP_LOGE(...) ((void)0)
typedef int esp_err_t;
typedef void *usb_host_client_handle_t,*usb_device_handle_t,*QueueHandle_t;
typedef struct { int event; struct {void *dev_hdl;} dev_gone; } usb_host_client_event_msg_t;
typedef struct { unsigned idVendor,idProduct; } usb_device_desc_t;
typedef struct { uint8_t len,type; uint16_t wTotalLength; uint8_t data[28]; } usb_config_desc_t;
typedef struct transfer {
    unsigned char data_buffer[8192];
    unsigned data_buffer_size,bEndpointAddress;
    int num_bytes,actual_num_bytes,flags,status;
    void *context,*device_handle;
    void (*callback)(struct transfer *);
} usb_transfer_t;
typedef struct {
    int max_num_event_msg;
    struct { void (*client_event_callback)(const usb_host_client_event_msg_t *,void *); void *callback_arg; } async;
} usb_host_client_config_t;
static uint8_t received[100000];
static unsigned used,device_pid,host_pid,ignored;
enum { NORMAL,SHORT_WRITE,FAIL_SUBMIT,TIMEOUT,REMOVED };
static int fault;
static unsigned submitted,halted,flushed;
static int64_t clock_us;
static usb_transfer_t transfer={.data_buffer_size=8192};
static usb_device_desc_t desc={0x04e8,0x331a};
static usb_config_desc_t mock_config={9,2,32,{1,1,0,128,50, 9,4,0,0,2,7,1,2,0, 7,5,2,2,0,2,0, 7,5,0x81,2,0,2,0}};
static usb_transfer_t input;
static unsigned in_submits,in_halts,in_flushes,in_clears,in_freed,probes;
static bool reject_in;
static int usage_step;
static const char counters[]="<root><AMPV><Count><DevTotalMonoCount>125</DevTotalMonoCount>"
    "<DevTotalColorCount>32</DevTotalColorCount></Count></AMPV></root>";
void request_port_status(void) { ++probes; }
static int mock_alloc(unsigned n,usb_transfer_t **out)
{
    if (n==512) {
        memset(&input,0,sizeof(input));
        input.data_buffer_size=512;
        *out=&input;
    } else *out=&transfer;
    return ESP_OK;
}
static void usb_host_transfer_free(usb_transfer_t *t)
{
    assert(t==&input);
    ++in_freed;
}
static int usb_host_endpoint_halt(void *dev,unsigned ep)
{
    if (ep==0x81) ++in_halts;
    else { assert(ep==2); ++halted; }
    return ESP_OK;
}
static int usb_host_endpoint_flush(void *dev,unsigned ep)
{
    if (ep==0x81) ++in_flushes;
    else { assert(ep==2); ++flushed; }
    return ESP_OK;
}
static int usb_host_endpoint_clear(void *dev,unsigned ep)
{
    assert(ep==0x81);
    ++in_clears;
    return ESP_OK;
}
static int usb_host_transfer_submit(usb_transfer_t *t)
{
    if (usage_step && t==&transfer) {
        if (usage_step==1 || usage_step==3) {
            uint8_t expected[16]={27,145,0,0,0,0,0,6,0,0,0,usage_step==1?1:2};
            assert(t->bEndpointAddress==2 && t->num_bytes==16 && !memcmp(t->data_buffer,expected,16));
            t->actual_num_bytes=16;
            host_pid^=1; device_pid^=1;
        } else {
            assert(t->bEndpointAddress==129 && t->num_bytes==512);
            if (usage_step==2) {
                memset(t->data_buffer,0,16);
                t->data_buffer[15]=sizeof(counters)-1;
                t->actual_num_bytes=16;
            } else {
                memcpy(t->data_buffer,counters,sizeof(counters)-1);
                t->actual_num_bytes=sizeof(counters)-1;
            }
        }
        ++usage_step;
        t->callback(t);
        return ESP_OK;
    }
    if (t==&input) {
        assert(t->bEndpointAddress==0x81 && t->num_bytes==512);
        ++in_submits;
        return reject_in?2:ESP_OK;
    }
    ++submitted;
    if (fault==FAIL_SUBMIT) return 2;
    if (fault==TIMEOUT || fault==REMOVED) return 0;
    if (fault==SHORT_WRITE) {
        t->actual_num_bytes=t->num_bytes-1;
        t->callback(t);
        return 0;
    }
    for (int i=0;i<t->num_bytes;i+=512) {
        unsigned n=t->num_bytes-i<512?t->num_bytes-i:512;
        if (host_pid==device_pid) {
            assert(used+n<=sizeof(received));
            memcpy(received+used,t->data_buffer+i,n);
            used+=n; device_pid^=1;
        } else ignored++;
        host_pid^=1;
    }
    t->actual_num_bytes=t->num_bytes;
    t->callback(t);
    return 0;
}
static int usb_host_interface_claim(void *client,void *dev,int iface,int alt)
{ host_pid=0; return 0; }
#define usb_host_device_open(c,a,d) (*(d)=&desc,0)
#define usb_host_get_device_descriptor(d,p) (*(p)=&desc,0)
#define usb_host_get_active_config_descriptor(d,p) (*(p)=&mock_config,0)
#define usb_host_device_close(...) 0
#define usb_host_interface_release(...) 0
#define usb_host_client_register(c,d) (*(d)=(void *)(c),0)
#define usb_host_transfer_alloc(n,f,t) mock_alloc(n,t)
static int mock_events(void);
#define usb_host_client_handle_events(...) mock_events()
#define esp_timer_get_time() clock_us
#define xQueueReceive(...) ((void)0,0)
#define xQueueSend(q,v,t) ((void)(v),1)
#define xQueueCreate(...) ((void *)1)
#define xTaskCreate(fn,...) ((void)(fn),1)
#define vQueueDelete(...) ((void)0)
#include "../main/usb_print.c"
int64_t test_seconds;
bool usb_prepare(const spool_t *s) { return true; }
static writer_t writer={.complete=true,.transfer=&transfer};
static int mock_events(void)
{
    clock_us+=100000;
    if (fault==REMOVED) {
        usb_host_client_event_msg_t disconnect={.event=USB_HOST_CLIENT_EVENT_DEV_GONE,.dev_gone={writer.dev}};
        event(&disconnect,&writer);
        if (flushed) transfer.callback(&transfer);
    }
    return ESP_ERR_TIMEOUT;
}
static void send_bytes(size_t n,uint8_t value)
{
    uint8_t buffer[54000];
    memset(buffer,value,n);
    spool_t s;
    output_begin(&s);
    assert(output_bytes(&s,buffer,n));
    assert(transmit(&writer,&s));
    assert(!output_finish(&s,false));
}

static void check_failure(int mode)
{
    assert(detach(&writer));
    device_pid=used=halted=flushed=submitted=0;
    fault=mode;
    spool_t s;
    output_begin(&s);
    unsigned char buf[8300]={0};
    assert(output_bytes(&s,buf,sizeof(buf)));
    unsigned successes=printer_sends();
    assert(!transmit(&writer,&s) && writer.failed && submitted==1);
    assert(printer_sends()==successes);
    assert(!transmit(&writer,&s) && submitted==1);
    if (mode==TIMEOUT) {
        assert(!writer.complete && !detach(&writer));
        transfer.callback(&transfer); // late completion releases the DMA buffer
    }
    if (mode==REMOVED) assert(writer.gone);
    assert(halted==(mode==TIMEOUT || mode==REMOVED) && flushed==halted);
    assert(!output_finish(&s,false));
    assert(writer.complete && detach(&writer));
    fault=NORMAL;
    send_bytes(513,4);
    assert(printer_sends()==successes+1 && used==513 && received[0]==4);
}

static void observe_tests(void)
{
    uint8_t *cfg=(uint8_t*)&mock_config;
    assert(in_submits==0 && writer.claimed);
    assert(has_input(cfg,32,writer.target));
    for (unsigned i=0;i<32;i++) assert(!has_input(cfg,i,writer.target));
    for (unsigned i=0;i<5;i++) {
        unsigned idx=(unsigned[]){12,16,27,28,30}[i];
        cfg[idx]^=1;
        assert(!has_input(cfg,32,writer.target));
        cfg[idx]^=1;
    }
    assert(input_markers((const uint8_t*)"@PJL STATUS CODE= ONLINE=",25)==15);
    assert(!input_markers((const uint8_t*)"STAT",4));
    spool_t s;
    output_begin(&s);
    unsigned char body[513]={0};
    assert(output_bytes(&s,body,sizeof(body)));
    s.sample=1;
    s.observe_in=true;
    unsigned prior=printer_claims();
    assert(transmit(&writer,&s) && writer.input_pending && in_submits==1);
    assert(!output_finish(&s,false));
    clock_us+=3000000;
    observe_tick(&writer,false);
    assert(probes==1 && !in_halts);
    memcpy(input.data_buffer,"STATUS",6);
    input.actual_num_bytes=6;
    input.callback(&input);
    observe_tick(&writer,false);
    assert(!writer.input && in_freed==1 && input.data_buffer[0]==0);
    observe_tick(&writer,true);
    observe_start(&writer,cfg,32);
    clock_us+=45000000;
    observe_tick(&writer,false);
    assert(writer.input_pending && in_halts==1 && in_flushes==1);
    assert(!detach(&writer) && in_freed==1 && !in_clears);
    input.status=USB_TRANSFER_STATUS_CANCELED;
    input.callback(&input);
    observe_tick(&writer,false);
    assert(in_clears==1 && in_freed==2 && !writer.input_pending);
    reject_in=true;
    observe_start(&writer,cfg,32);
    assert(in_freed==3 && !writer.input);
    reject_in=false;
    send_bytes(512,5);
    assert(printer_claims()==prior && !writer.failed && in_submits==3);
    observe_start(&writer,cfg,32);
    writer.gone=true;
    assert(!detach(&writer) && in_freed==3);
    input.status=5;
    input.callback(&input);
    assert(detach(&writer) && in_freed==4 && in_halts==1 && in_clears==1);
    puts("Bulk IN: descriptors, data, timeout, late callback, submit failure, OUT continuity and unplug OK.");
}

int main(void)
{
    transfer.context=&writer;
    transfer.callback=complete;
    output_detected((printer_port_t){.address=3,.endpoint=2});
    assert(output_mode_set(PAPER_AUTO));
    send_bytes(47,1);
    send_bytes(53114,2);
    send_bytes(513,3);
    assert(ignored==0 && used==47+53114+513 && received[47]==2);
    assert(printer_claims()==1 && printer_sends()==3);
    ampv_reply_t stats={0};
    spool_t query={.target=writer.target,.ampv=&stats};
    usage_step=1;
    assert(transmit(&writer,&query) && usage_step==5);
    assert(stats.mono==125 && stats.color==32 && !strcmp(stats.result,"ok"));
    assert(transfer.bEndpointAddress==2 && transfer.data_buffer[0]==0 && transfer.data_buffer[53]==0);
    assert(printer_claims()==1 && printer_sends()==3);
    usage_step=0;
    send_bytes(512,7);
    assert(used==47+53114+513+512 && ignored==0);
    assert(!ampv_parse(&stats,(const uint8_t *)counters,44));
    assert(!ampv_length((uint8_t[16]){[12]=1}));
    puts("AMPV commands, header, counters, cleared buffer and next OUT OK.");
    usb_host_client_event_msg_t disconnect={.event=USB_HOST_CLIENT_EVENT_DEV_GONE,.dev_gone={writer.dev}};
    event(&disconnect,&writer);
    assert(writer.gone && detach(&writer));
    device_pid=0; used=0;
    send_bytes(47,1);
    assert(printer_claims()==2 && used==47);
    assert(detach(&writer)); // model the old release between wake and body
    send_bytes(53114,2);
    assert(ignored==1 && used==47+53114-512);
    check_failure(FAIL_SUBMIT);
    check_failure(SHORT_WRITE);
    check_failure(TIMEOUT);
    check_failure(REMOVED);
    observe_tests();
    puts("Short write, rejected submit, timeout with late callback, removal and reconnection OK.");
    puts("Persistent USB: all bytes delivered. Reopened pipe model: first 512 bytes missing.");
}
