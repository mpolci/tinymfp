// One persistent USB client owns the interface until DEV_GONE. Releasing
// it destroys the DWC pipe and its DATA0/DATA1 state on the host alone.
// The daemon keeps running on app_main during transfers and wake delays.
#include <stdatomic.h>
#include <stdlib.h>
#include "ampv.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include <string.h>
#include "usb/usb_host.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "usb_print.h"
#include "usb_trace.h"
#include "device_status.h"

typedef struct {
    usb_host_client_handle_t client;
    usb_device_handle_t dev;
    usb_transfer_t *transfer,*input;
    bool input_pending,input_canceling,input_halted;
    int64_t observe_until,next_probe;
    printer_port_t target;
    bool complete, gone, claimed, failed;
    unsigned confirmed,blocks;
} writer_t;

static void event(const usb_host_client_event_msg_t *e,void *arg)
{
    writer_t *w=arg;
    if (e->event==USB_HOST_CLIENT_EVENT_DEV_GONE && e->dev_gone.dev_hdl==w->dev) w->gone=true;
}

static void complete(usb_transfer_t *t)
{
    writer_t *w=t->context;
    w->complete=true;
}

// Only the confirmed CLP-365 layout is eligible. An alternate setting,
// another interface or a different packet size must never be guessed.
static bool has_input(const uint8_t *cfg,size_t n,printer_port_t p)
{
    if (p.interface!=0 || p.endpoint!=2 || n<9) return false;
    bool selected=false;
    unsigned matches=0;
    for (size_t i=9;i<n;) {
        const uint8_t *d=cfg+i;
        if (n-i<2 || d[0]<2 || d[0]>n-i) return false;
        if (d[1]==4) {
            selected=d[0]>=9 && d[2]==0 && d[3]==0 && d[4]==2 &&
                     d[5]==7 && d[6]==1 && d[7]==2;
        } else if (selected && d[1]==5 && d[0]>=7 && d[2]==0x81 &&
                   (d[3]&3)==2 && d[4]==0 && d[5]==2) ++matches;
        i+=d[0];
    }
    return matches==1;
}

// Do not retain response contents. A marker only indicates that the
// sequence occurred in a packet; it does not identify a printer state.
static unsigned input_markers(const uint8_t *p,size_t n)
{
    static const char *const tokens[]={"@PJL","STATUS","CODE=","ONLINE="};
    unsigned bits=0;
    for (unsigned j=0;j<4;j++) {
        size_t len=strlen(tokens[j]);
        for (size_t i=0;i+len<=n;i++) {
            if (!memcmp(p+i,tokens[j],len)) { bits|=1u<<j; break; }
        }
    }
    return bits;
}

static void input_done(usb_transfer_t *t)
{
    writer_t *w=t->context;
    int n=t->actual_num_bytes;
    if (t->status==USB_TRANSFER_STATUS_COMPLETED && n>=0 && n<=512) {
        unsigned markers=input_markers(t->data_buffer,(size_t)n);
        USB_EVENT("in_data",n,markers);
        (void)markers;
    } else if (t->status==USB_TRANSFER_STATUS_CANCELED && w->input_canceling) {
        USB_EVENT("in_canceled",t->status,n);
    } else {
        USB_EVENT("in_error",t->status,n);
    }
    memset(t->data_buffer,0,512);
    w->input_pending=false;
}

// Called in the writer task, never inside a USB callback. Keep the
// independent transfer alive until the stack delivers its callback.
static void observe_tick(writer_t *w,bool stop)
{
    int64_t now=esp_timer_get_time();
    if (w->observe_until && (stop || w->gone || now>=w->observe_until)) {
        w->observe_until=0;
        USB_EVENT("in_end",w->input_pending,w->gone?2:stop?1:0);
        if (w->input_pending && !w->gone) {
            w->input_canceling=true;
            esp_err_t halt=usb_host_endpoint_halt(w->dev,0x81);
            w->input_halted=halt==ESP_OK;
            esp_err_t flush=w->input_halted?usb_host_endpoint_flush(w->dev,0x81):halt;
            USB_EVENT("in_stop",halt,flush);
            (void)flush;
        }
    }
    if (w->observe_until && now>=w->next_probe) {
        w->next_probe=now+3000000;
        request_port_status();
    }
    if (w->input && !w->input_pending) {
        if (w->input_halted && !w->gone) {
            esp_err_t result=usb_host_endpoint_clear(w->dev,0x81);
            USB_EVENT("in_clear",result,0);
            (void)result;
        }
        usb_host_transfer_free(w->input);
        w->input=NULL;
        w->input_canceling=w->input_halted=false;
    }
}

static void observe_start(writer_t *w,const uint8_t *cfg,size_t n)
{
    if (w->input || !has_input(cfg,n,w->target)) {
        USB_EVENT("in_skip",w->input!=NULL,0);
        return;
    }
    usb_transfer_t *t=NULL;
    esp_err_t err=usb_host_transfer_alloc(512,0,&t);
    if (err!=ESP_OK) { USB_EVENT("in_alloc_error",err,0); return; }
    w->input=t;
    t->device_handle=w->dev;
    t->bEndpointAddress=0x81;
    t->context=w;
    t->callback=input_done;
    t->num_bytes=512;
    t->flags=0;
    w->input_pending=true;
    w->observe_until=esp_timer_get_time()+45000000;
    w->next_probe=esp_timer_get_time()+3000000;
    USB_EVENT("in_start",0x81,512);
    err=usb_host_transfer_submit(t);
    if (err!=ESP_OK) {
        w->input_pending=false;
        w->observe_until=0;
        USB_EVENT("in_submit_error",err,0);
        observe_tick(w,true);
    }
}

static bool send_packet(void *arg,const uint8_t *bytes,size_t n,bool last)
{
    writer_t *w=arg;
    usb_transfer_t *t=w->transfer;
    if (w->gone || n>t->data_buffer_size) return false;
    memcpy(t->data_buffer,bytes,n);
    t->num_bytes=n;
    t->flags=last?USB_TRANSFER_FLAG_ZERO_PACK:0;
    w->complete=false;
    if (!w->blocks) USB_EVENT("bulk_first",n,last);
    if (usb_host_transfer_submit(t)!=ESP_OK) { w->complete=true; return false; }
    const int64_t limit=esp_timer_get_time()+15000000;
    bool canceled=false;
    while (!w->complete) {
        esp_err_t err=usb_host_client_handle_events(w->client,pdMS_TO_TICKS(100));
        if (!w->complete && !canceled &&
            (w->gone || esp_timer_get_time()>=limit || (err!=ESP_OK && err!=ESP_ERR_TIMEOUT))) {
            canceled=true;
            usb_host_endpoint_halt(w->dev,t->bEndpointAddress);
            usb_host_endpoint_flush(w->dev,t->bEndpointAddress);
        }
        // Never free a submitted DMA buffer until its callback runs.
        if (canceled && !w->complete && esp_timer_get_time()>limit+3000000) return false;
    }
    if (canceled || w->gone || t->status!=USB_TRANSFER_STATUS_COMPLETED ||
        t->actual_num_bytes!=(int)n) {
        USB_EVENT("bulk_error",t->status,t->actual_num_bytes);
        return false;
    }
    w->confirmed+=n;
    ++w->blocks;
    if (last) USB_EVENT("bulk_last",w->confirmed,w->blocks);
    return true;
}

static atomic_uint claims, sends;
static QueueHandle_t requests, replies;

unsigned printer_claims(void) { return claims; }
unsigned printer_sends(void) { return sends; }

static bool detach(writer_t *w)
{
    // Do not free pending DMA buffers, even when cancellation timed out.
    observe_tick(w,true);
    if (!w->complete || w->input_pending) return false;
    if (w->claimed) {
        if (usb_host_interface_release(w->client,w->dev,w->target.interface)!=ESP_OK)
            return false;
        w->claimed=false;
    }
    if (w->dev && usb_host_device_close(w->client,w->dev)!=ESP_OK) return false;
    w->dev=NULL;
    w->gone=false;
    w->failed=false;
    return true;
}

// Separate from document submission. The persistent writer owns both pipes.
// On an uncertain transfer retain DMA, stop the exchange and require reconnect.
static bool service_io(writer_t *w,bool input,unsigned want)
{
    usb_transfer_t *t=w->transfer;
    if (!want || want>8192 || w->gone || !w->complete) return false;
    t->bEndpointAddress=input?0x81:w->target.endpoint;
    t->num_bytes=input?((want+511)&~511u):want;
    t->flags=0;
    w->complete=false;
    if (usb_host_transfer_submit(t)!=ESP_OK) {
        w->complete=true;
        return false;
    }
    int64_t end=esp_timer_get_time()+5000000;
    while (!w->complete) {
        esp_err_t err=usb_host_client_handle_events(w->client,pdMS_TO_TICKS(40));
        if (!w->complete && (w->gone || esp_timer_get_time()>=end ||
            (err!=ESP_OK && err!=ESP_ERR_TIMEOUT))) {
            if (!w->gone) {
                usb_host_endpoint_halt(w->dev,t->bEndpointAddress);
                usb_host_endpoint_flush(w->dev,t->bEndpointAddress);
            }
            return false;
        }
    }
    return !w->gone && t->status==USB_TRANSFER_STATUS_COMPLETED &&
           t->actual_num_bytes==(int)want;
}

static bool read_usage(writer_t *w,ampv_reply_t *r)
{
    if (w->input || !w->complete || !w->claimed || w->gone) return false;
    usb_transfer_t *t=w->transfer;
    uint8_t *xml=NULL;
    bool ok=false;
    r->result="header_io";
    ampv_command(t->data_buffer,1);
    if (!service_io(w,false,16) || !service_io(w,true,16)) goto done;
    r->length=ampv_length(t->data_buffer);
    if (!r->length) { r->result="length"; goto done; }
#ifdef ESP_PLATFORM
    xml=heap_caps_malloc(r->length,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
#else
    xml=malloc(r->length);
#endif
    if (!xml) { r->result="memory"; goto done; }
    r->result="data_io";
    ampv_command(t->data_buffer,2);
    if (!service_io(w,false,16)) goto done;
    for (unsigned off=0;off<r->length;) {
        unsigned n=r->length-off;
        if (n>8192) n=8192;
        if (!service_io(w,true,n)) goto done;
        memcpy(xml+off,t->data_buffer,n);
        off+=n;
    }
    ok=true;
    r->result=ampv_parse(r,xml,r->length)?"ok":"format";
done:
    if (xml) {
        volatile uint8_t *p=xml;
        for (unsigned i=0;i<r->length;i++) p[i]=0;
        free(xml);
    }
    if (w->complete) {
        memset(t->data_buffer,0,8192);
        t->bEndpointAddress=w->target.endpoint;
    }
    if (!ok) w->failed=true;
    USB_EVENT("ampv",r->length,ok);
    return ok;
}

static bool transmit(writer_t *w,spool_t *s)
{
    if (!w->complete || w->failed || w->gone || s->simulate || !s->target.endpoint) return false;
    if (!w->dev) {
        usb_device_handle_t dev;
        if (usb_host_device_open(w->client,s->target.address,&dev)!=ESP_OK) return false;
        w->dev=dev;
        w->target=s->target;
    }
    if (memcmp(&w->target,&s->target,sizeof(s->target))) return false;
    // Revalidate the cached descriptors on each request. The spool writer
    // also checks the generation before copying each chunk.
    printer_port_t p={.address=s->target.address};
    const usb_device_desc_t *d;
    const usb_config_desc_t *cfg;
    if (usb_host_get_device_descriptor(w->dev,&d)!=ESP_OK ||
        usb_host_get_active_config_descriptor(w->dev,&cfg)!=ESP_OK ||
        !printer_port((const uint8_t*)cfg,cfg->wTotalLength,d->idVendor,d->idProduct,&p) ||
        p.interface!=s->target.interface || p.endpoint!=s->target.endpoint) {
        if (!w->claimed && !detach(w)) w->failed=true;
        return false;
    }
    if (!w->claimed) {
        if (usb_host_interface_claim(w->client,w->dev,p.interface,0)!=ESP_OK) {
            if (!detach(w)) w->failed=true;
            return false;
        }
        w->claimed=true;
        ++claims;
        USB_EVENT("claim",claims,p.endpoint);
        w->transfer->device_handle=w->dev;
        w->transfer->bEndpointAddress=p.endpoint;
    }
    if (s->ampv) {
        if (s->head || s->size || !has_input((const uint8_t *)cfg,cfg->wTotalLength,p))
            return false;
        return read_usage(w,s->ampv);
    }
    observe_tick(w,true);
    if (s->observe_in && s->sample==1)
        observe_start(w,(const uint8_t*)cfg,cfg->wTotalLength);
    w->confirmed=w->blocks=0;
    if (!spool_write(s,send_packet,w)) {
        observe_tick(w,true);
        USB_EVENT("bulk_abort",w->confirmed,w->blocks);
        w->failed=true;
        return false;
    }
    ++sends;
    return true;
}

static void printer_task(void *arg)
{
    static writer_t w={.complete=true};
    const usb_host_client_config_t conf={.max_num_event_msg=12,
        .async={.client_event_callback=event,.callback_arg=&w}};
    bool ready=usb_host_client_register(&conf,&w.client)==ESP_OK &&
               usb_host_transfer_alloc(8192,0,&w.transfer)==ESP_OK;
    if (ready) {
        w.transfer->context=&w;
        w.transfer->callback=complete;
    } else ESP_LOGE("printer","USB writer unavailable");
    for (;;) {
        spool_t *s=NULL;
        xQueueReceive(requests,&s,pdMS_TO_TICKS(40));
        if (ready) {
            usb_host_client_handle_events(w.client,0);
            observe_tick(&w,false);
            if (w.gone && w.complete) detach(&w);
        }
        if (s) {
            bool ok=ready && transmit(&w,s);
            xQueueSend(replies,&ok,portMAX_DELAY);
        }
    }
}

bool usb_writer_start(void)
{
    requests=xQueueCreate(1,sizeof(spool_t *));
    replies=xQueueCreate(1,sizeof(bool));
    if (requests && replies && xTaskCreate(printer_task,"usb-writer",10240,NULL,5,NULL)==pdPASS)
        return true;
    if (requests) vQueueDelete(requests);
    if (replies) vQueueDelete(replies);
    requests=replies=NULL;
    return false;
}

bool usb_print(spool_t *s)
{
    // IPP and the manual wake worker are mutually exclusive. Wait until
    // the writer has finished reading the caller-owned spool.
    bool ok=false;
    if (!requests || xQueueSend(requests,&s,0)!=pdTRUE) return false;
    while (xQueueReceive(replies,&ok,portMAX_DELAY)!=pdTRUE) {}
    return ok;
}
