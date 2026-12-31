#include "usb_print.h"
#include "usb_trace.h"
#include "network.h"
#include "device_status.h"
#include "toner.h"
#include "samsung_probe.h"
#include "engine.h"
#include "ampv.h"
#include "ipp.h"
#include "wake.h"
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_psram.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "usb/usb_host.h"
#include "display.h"

static const char *TAG = "tinymfp";
static usb_host_client_handle_t client;
static usb_snapshot_t status;
static atomic_int port_status=PORT_MISSING;
static atomic_bool refresh;
static atomic_uint started, readings;
static usb_transfer_t *probe;
static bool pending,stale,vendor;
static printer_port_t observed;
static int64_t requested, retry;
int printer_port_status(void) { return port_status; }
void request_port_status(void) { refresh=true; }

// HTTPS is single-threaded. Only app_main may use the host client or DMA.
// A single maintenance reservation covers the entire bounded exchange.
enum { DIAG_IDLE,DIAG_QUEUED,DIAG_ACTIVE,DIAG_DONE };
static atomic_int diag_state;
static unsigned diag_code;
static char diag_result[512];
static int diag_len;
static int64_t diag_limit;
static bool diagnostic,tracking;
static bool counts_supported,version_supported;
static printer_port_t usage_target;

static void diag_finish(const char *error,const uint8_t *data,unsigned bytes)
{
    if (diag_state!=DIAG_ACTIVE && diag_state!=DIAG_QUEUED) return;
    if (diag_code==0xe0 || diag_code==0x100) {
        bool ok=!error && data && bytes<=255;
        usage_target=diag_code==0xe0 && ok && samsung_supports_ampv(data,bytes)
                     ?observed:(printer_port_t){0};
        if (diag_code==0xe0) counts_supported=ok && samsung_supports_counts(data,bytes);
        else version_supported=ok && samsung_supports_version(data,bytes);
    }
    USB_EVENT("diag_result",diag_code,error?-1:(int)bytes);
    diag_len=samsung_report(diag_result,sizeof(diag_result),diag_code,data,bytes,error,esp_timer_get_time());
    diag_state=DIAG_DONE;
}

int samsung_probe(char kind,char *dst,size_t cap)
{
    // A usage request always checks the live extended command list first.
    unsigned code=samsung_request(kind=='A'?'E':kind);
    if (!code || diag_state!=DIAG_IDLE || printer_port_status()<0 || !job_maintenance(true))
        return 0;
    diag_code=code;
    diag_limit=esp_timer_get_time()+3500000;
    diag_state=DIAG_QUEUED;
    while (diag_state!=DIAG_DONE) vTaskDelay(pdMS_TO_TICKS(20));
    int n=diag_len;
    if (kind=='A') {
        ampv_reply_t reply={.result="unavailable"};
        toner_view_t v=toner_view();
        if (usage_target.endpoint && v.samsung && v.samsung->verified &&
            (!strcmp(v.samsung->name,"PowerSave") || !strcmp(v.samsung->name,"Ready")) &&
            !output_recent() && (printer_port_status()==PORT_READY || printer_port_status()==PORT_AMBIGUOUS)) {
            spool_t query={.target=usage_target,.ampv=&reply};
            usb_print(&query);
            toner_refresh();
            request_port_status();
        }
        if (!strcmp(reply.result,"ok"))
            n=snprintf(dst,cap,"{\"result\":\"ok\",\"bytes\":%u,\"mono\":%u,\"color\":%u}",
                       reply.length,reply.mono,reply.color);
        else n=snprintf(dst,cap,"{\"result\":\"%s\",\"bytes\":%u}",reply.result,reply.length);
        if (n<0 || (size_t)n>=cap) n=-1;
    } else if (n>0 && (size_t)n<=cap) memcpy(dst,diag_result,n);
    else n=-1;
    diag_state=DIAG_IDLE;
    job_maintenance(false);
    return n;
}

// Keep the device open and DMA memory alive until the callback has run.
// Never send a reset, PJL command or bulk data while polling the status.
static void probe_done(usb_transfer_t *t)
{
    pending=false;
    if (stale) { USB_EVENT("late",started,t->status); return; }
    if (tracking) {
        int64_t now=esp_timer_get_time();
        int n=t->actual_num_bytes-8;
        bool ok=t->status==USB_TRANSFER_STATUS_COMPLETED && n==75 && now-requested<=2000000;
        toner_view_t v=toner_view();
        int64_t ready_at=v.samsung && !strcmp(v.samsung->name,"Ready")?v.measured_us:0;
        engine_result(ok?t->data_buffer+8:NULL,ok?75:0,now,ready_at);
        return;
    }
    if (diagnostic) {
        int n=t->actual_num_bytes-8;
        if (esp_timer_get_time()-requested>2000000) diag_finish("timeout",NULL,0);
        else if (t->status!=USB_TRANSFER_STATUS_COMPLETED || n<0 ||
                 n>(int)samsung_length(diag_code)) diag_finish("usb_error",NULL,0);
        else diag_finish(NULL,t->data_buffer+8,(unsigned)n);
        return;
    }
    if (vendor) {
        if (esp_timer_get_time()-requested>2000000) {
            USB_EVENT("toner_timeout",0,0);
            toner_complete("timeout",NULL,0);
            request_port_status();
            return;
        }
        int n=t->actual_num_bytes-8;
        bool ok=t->status==USB_TRANSFER_STATUS_COMPLETED && n>=0 && n<=TONER_CAPACITY;
        USB_EVENT("toner_result",t->status,n);
        toner_complete(ok?NULL:"usb_error",t->data_buffer+8,ok?(unsigned)n:0);
        return;
    }
    bool ok=t->status==USB_TRANSFER_STATUS_COMPLETED && t->actual_num_bytes==9;
    int sample=ok?(int)t->data_buffer[8]:PORT_UNKNOWN;
    USB_EVENT(ok?"port":"probe_error",started,ok?sample:(int)t->status);
    port_status=sample;
    readings=started;
}

// Called only by a worker. app_main must stay free to service the USB daemon.
int read_fresh_port(void)
{
    unsigned prior=started;
    request_port_status();
    int64_t end=esp_timer_get_time()+3000000;
    while (esp_timer_get_time()<end) {
        unsigned done=readings;
        int sample=printer_port_status();
        if (sample==PORT_MISSING) return PORT_MISSING;
        if ((int32_t)(done-prior)>0 && !refresh && sample!=PORT_WAITING && done==started)
            return sample;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    USB_EVENT("fresh_timeout",prior,started);
    return PORT_UNKNOWN;
}

static void monitor(printer_port_t target)
{
    int64_t now=esp_timer_get_time();
    bool changed=memcmp(&observed,&target,sizeof(target))!=0;
    if (changed) {
        toner_disconnect();
        engine_reset();
        counts_supported=version_supported=false;
        if (diag_state==DIAG_QUEUED) diag_finish("changed",NULL,0);
        observed=target;
        port_status=target.endpoint?PORT_UNKNOWN:PORT_MISSING;
    }
    if (!target.endpoint || pending) return;
    diagnostic=diag_state==DIAG_QUEUED;
    vendor=!diagnostic && (toner_queued() || (!changed && !refresh && now<retry && toner_background()));
    tracking=false;
    if (!diagnostic && !vendor && !changed && !refresh && now<retry && port_status>=0 && job_usb_idle()) {
        job_view_t j=job_view();
        if (j.state!=3 && j.state!=5)
            tracking=engine_due(now,printer_sends(),wake_count(),j.id,!j.simulate && j.state==9);
    }
    if (diagnostic) {
        diag_state=DIAG_ACTIVE;
        if ((diag_code==0xac && !counts_supported) || (diag_code==0x56 && !version_supported)) {
            diag_finish("not_advertised",NULL,0);
            return;
        }
        USB_EVENT("diag_read",diag_code,samsung_length(diag_code));
    } else if (vendor) {
        USB_EVENT("toner_read",target.interface,TONER_CAPACITY);
    } else if (!tracking) {
        bool ask=atomic_exchange(&refresh,false);
        if (!changed && !ask && now<retry) return;
        retry=now+(port_fault(port_status)?10000000:30000000);
        ++started;
        USB_EVENT("probe",started,ask);
    }
    usb_device_handle_t dev;
    if ((!probe && usb_host_transfer_alloc(TONER_TRANSFER,0,&probe)!=ESP_OK) ||
        usb_host_device_open(client,target.address,&dev)!=ESP_OK) {
        if (tracking) { engine_result(NULL,0,now,false); return; }
        if (diagnostic) { diag_finish("unavailable",NULL,0); return; }
        if (vendor) { toner_complete("unavailable",NULL,0); return; }
        USB_EVENT("probe_unavailable",started,0);
        port_status=PORT_UNKNOWN;
        readings=started;
        return;
    }
    const usb_device_desc_t *d;
    if (usb_host_get_device_descriptor(dev,&d)==ESP_OK &&
        d->idVendor==0x04e8 && d->idProduct==0x331a && d->bMaxPacketSize0==64) {
        // Keep wLength exact. ESP-IDF needs whole 64-byte packets in the DMA buffer.
        const uint8_t standard[]={0xa1,1,0,0,target.interface,0,1,0};
        unsigned op=diagnostic?diag_code:tracking?5:2;
        unsigned length=diagnostic?samsung_length(op):TONER_CAPACITY;
        const uint8_t samsung[]={op==0x100?0xa1:0xc1,(uint8_t)op,0,op==0xe0?1:0,
                                 op==0x100?0:target.interface,op==0x100?target.interface:0,length,0};
        bool extended=vendor || diagnostic || tracking;
        memcpy(probe->data_buffer,extended?samsung:standard,8);
        probe->device_handle=dev;
        probe->bEndpointAddress=0;
        probe->num_bytes=extended && length>64?TONER_TRANSFER:72;
        probe->callback=probe_done;
        if (usb_host_transfer_submit_control(client,probe)==ESP_OK) {
            requested=now;
            if (!extended) port_status=PORT_WAITING;
            stale=false;
            pending=true;
            return;
        }
        probe->device_handle=NULL;
    }
    usb_host_device_close(client,dev);
    if (tracking) { engine_result(NULL,0,now,false); return; }
    if (diagnostic) { diag_finish("rejected",NULL,0); return; }
    if (vendor) { toner_complete("rejected",NULL,0); return; }
    USB_EVENT("probe_rejected",started,0);
    port_status=PORT_UNKNOWN;
    readings=started;
}

// Called by the host daemon, including for hubs hidden from NEW_DEV clients.
static bool descriptor_seen(const usb_device_desc_t *d, uint8_t *configuration)
{
    status.last_vid = d->idVendor;
    status.last_pid = d->idProduct;
    ESP_LOGI(TAG, "Descriptor %04x:%04x class %02x", d->idVendor, d->idProduct, d->bDeviceClass);
    return true;
}

static void client_event(const usb_host_client_event_msg_t *event, void *arg)
{
    if (event->event==USB_HOST_CLIENT_EVENT_DEV_REMOVED) {
        stale=true;
        toner_disconnect();
        engine_reset();
        diag_finish("removed",NULL,0);
        observed=(printer_port_t){0};
        port_status=PORT_MISSING;
        trace_device(observed,NULL,0);
        output_detected(observed);
    }
}

static esp_err_t start_usb(void)
{
    // Default peripheral on P4 is the HS controller. Leave FS Serial/JTAG alone.
    const usb_host_config_t host = {
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
        .enum_filter_cb = descriptor_seen,
    };
    esp_err_t err = usb_host_install(&host);
    if (err != ESP_OK) return err;
    const usb_host_client_config_t config = {
        .is_synchronous = false,
        .max_num_event_msg = 12,
        .flags.notify_dev_removed = 1,
        .async.client_event_callback = client_event,
    };
    return usb_host_client_register(&config, &client);
}

static esp_err_t scan(void)
{
    // Only configured devices appear here. Read cached descriptors without
    // claiming interfaces, including those managed by the internal hub driver.
    uint8_t addr[16];
    int count = 0;
    esp_err_t err = usb_host_device_addr_list_fill(sizeof(addr), addr, &count);
    if (err != ESP_OK) return err;
    unsigned samsung_count=0;
    printer_port_t target={0};
    status.via = status.printer = false;
    status.count = 0;
    memset(status.devices, 0, sizeof(status.devices));
    for (int i = 0; i < count; ++i) {
        usb_device_handle_t dev;
        if (usb_host_device_open(client, addr[i], &dev) != ESP_OK) continue;
        const usb_device_desc_t *d;
        usb_device_info_t info;
        if (usb_host_get_device_descriptor(dev, &d) == ESP_OK &&
            usb_host_device_info(dev, &info) == ESP_OK) {
            bool via = d->idVendor == 0x2109 && d->idProduct == 0x2813;
            bool printer = d->idVendor == 0x04e8 && d->idProduct == 0x331a;
            status.via |= via;
            status.printer |= printer;
            if (printer) {
                ++samsung_count;
                const usb_config_desc_t *cfg;
                printer_port_t found={.address=addr[i]};
                if (usb_host_get_active_config_descriptor(dev,&cfg)==ESP_OK) {
                    if (printer_port((const uint8_t *)cfg,cfg->wTotalLength,d->idVendor,d->idProduct,&found))
                        target=found;
                    if (samsung_count==1) trace_device(found,(const uint8_t *)cfg,cfg->wTotalLength);
                } else trace_device(found,NULL,0);
            }
            if (status.count < 4) {
                const char *label = via ? "Hub VIA" : printer ? "Samsung" :
                                    d->bDeviceClass == 9 ? "Hub" : "USB";
                snprintf(status.devices[status.count], sizeof(status.devices[0]),
                         "%04X:%04X    %s    %s", d->idVendor, d->idProduct,
                         info.speed == USB_SPEED_HIGH ? "HS" : info.speed == USB_SPEED_FULL ? "FS" : "LS", label);
            }
            ++status.count;
        }
        err = usb_host_device_close(client, dev);
        if (err != ESP_OK) return err;
    }
    if (samsung_count!=1) { target=(printer_port_t){0}; trace_device(target,NULL,0); }
    output_detected(target);
    monitor(target);
    return ESP_OK;
}

void app_main(void)
{
    ESP_LOGI(TAG, "PSRAM %u MiB", (unsigned)(esp_psram_get_size() >> 20));
    network_load_settings();
    display_init();
    touch_start();
    status.error = start_usb();
    if (status.error==ESP_OK && !usb_writer_start()) ESP_LOGE(TAG,"USB writer task unavailable");
    network_start();
    ESP_LOGI(TAG, "USB host HS: %s", esp_err_to_name(status.error));
    int64_t next = 0;
    // One task services the library, client and LVGL. No shared callback state.
    for (;;) {
        if (status.error == ESP_OK) {
            uint32_t flags;
            esp_err_t err = usb_host_lib_handle_events(pdMS_TO_TICKS(10), &flags);
            if (err == ESP_OK || err == ESP_ERR_TIMEOUT)
                err = usb_host_client_handle_events(client, 0);
            if (err != ESP_OK && err != ESP_ERR_TIMEOUT) status.error = err;
        } else {
            vTaskDelay(pdMS_TO_TICKS(20));
        }
        if (display_tick()) next=0;
        int64_t now = esp_timer_get_time();
        if (probe && probe->device_handle && !pending) {
            usb_host_device_close(client,probe->device_handle);
            probe->device_handle=NULL;
            // Publish the levels and service any waiting print preflight now.
            if (vendor || diagnostic || tracking) next=0;
        }
        if (diag_state==DIAG_QUEUED) {
            if (now>=diag_limit || status.error!=ESP_OK) diag_finish("unavailable",NULL,0);
            else if (!pending) next=0;
        }
        toner_expire();
        engine_expire(now);
        if (pending && !stale && now-requested>2000000) {
            if (tracking) {
                engine_result(NULL,0,now,false);
                request_port_status();
            } else if (diagnostic) {
                diag_finish("timeout",NULL,0);
                request_port_status();
            } else if (vendor) {
                USB_EVENT("toner_timeout",0,0);
                // A Samsung timeout cannot clear an existing class fault.
                request_port_status();
                toner_complete("timeout",NULL,0);
            } else {
                USB_EVENT("probe_timeout",started,0);
                port_status=PORT_UNKNOWN;
                readings=started;
            }
            stale=true;
        }
        if (now >= next) {
            next = now + 1000000;
            if (status.error == ESP_OK && !pending) status.error = scan();
            if (status.error!=ESP_OK) {
                toner_disconnect();
                engine_reset();
                output_detected((printer_port_t){0});
            }
            unsigned uptime = (unsigned)(now / 1000000);
            display_update(&status, uptime);
            if (uptime % 5 == 0)
                ESP_LOGI(TAG, "t=%us PSRAM=%u MiB host=%s devices=%u VIA=%d Samsung=%d",
                    uptime, (unsigned)(esp_psram_get_size() >> 20), esp_err_to_name(status.error),
                    status.count, status.via, status.printer);
        }
    }
}
