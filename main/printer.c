#include "ui_language.h"
#include <stdio.h>
#include <unistd.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "lwip/sockets.h"
#include "mdns.h"
#include "ipp.h"
#include "display.h"
#include "device_status.h"
#include "wake.h"

static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
static print_info_t latest;
static bool ready;

void print_received(const print_info_t *info)
{
    portENTER_CRITICAL(&mux);
    latest = *info;
    portEXIT_CRITICAL(&mux);
    display_wake();
    if (info->physical) request_port_status();
}

void printer_summary(char *line, size_t capacity, bool details)
{
    portENTER_CRITICAL(&mux);
    print_info_t p = latest;
    bool active = ready;
    portEXIT_CRITICAL(&mux);
    job_view_t j=job_view();
    if (!active) snprintf(line, capacity, UI("IPP inactive", "IPP non attivo"));
    else if (wake_active()) snprintf(line,capacity,"%s",wake_message());
    else if (j.state==5 || j.state==3)
        snprintf(line,capacity,"%s  #%u  p.%u  %u%%",j.message,(unsigned)j.id,(unsigned)j.page,(unsigned)j.percent);
    else if (j.state==7 || j.state==8)
        snprintf(line,capacity,"#%u  %s",(unsigned)j.id,j.message);
    else if (!p.id) snprintf(line, capacity, UI("Waiting for a document", "In attesa di un documento"));
    else {
        int n = snprintf(line, capacity, UI("%s %s  #%u  %u pp.  %u KiB", "%s %s  #%u  %u pag.  %u KiB"),p.physical?"USB":"Sim.",
            p.output.bands>54*p.pages?"CMYK":"K",
            (unsigned)p.id, (unsigned)p.pages, (unsigned)((p.output.bytes+1023)/1024));
        if (details && n > 0 && (size_t)n < capacity)
            snprintf(line+n,capacity-n,UI(" / %u bands / First URF page %s %u x %u px, %u dpi, %u bpp / CRC %08X / %u ms", " / %u fasce / Prima pagina URF %s %u x %u px, %u dpi, %u bpp / CRC %08X / %u ms"),
                     (unsigned)p.output.bands, p.bits==24 ? "RGB" : "Gray", (unsigned)p.width,
                     (unsigned)p.height, (unsigned)p.dpi, (unsigned)p.bits,(unsigned)p.output.crc,(unsigned)p.elapsed_ms);
    }
}

static esp_err_t announce(void)
{
    mdns_txt_item_t txt[] = {
        {"txtvers","1"},{"qtotal","1"},{"rp","ipp/print"},{"ty",PRINTER_NAME},
        {"note","TinyMFP - CLP-365 USB"},{"product","(Guition ESP32-P4)"},
        {"pdl","image/urf"},{"URF",URF_FEATURES},{"Color","T"},{"Duplex","F"},
        {"PaperMax","legal-A4"},{"priority","0"},{"adminurl","https://" P4_HOST ".local/"}
    };
    esp_err_t err = mdns_init();
    if (err == ESP_OK) err = mdns_hostname_set(P4_HOST);
    if (err == ESP_OK) err = mdns_service_add(PRINTER_NAME,"_ipp","_tcp",631,txt,sizeof(txt)/sizeof(txt[0]));
    if (err == ESP_OK) err = mdns_service_subtype_add_for_host(PRINTER_NAME,"_ipp","_tcp",NULL,"_universal");
    return err;
}

static QueueHandle_t connections;
static void worker(void *arg)
{
    for (;;) {
        int fd;
        if (xQueueReceive(connections,&fd,portMAX_DELAY)) {
            ipp_serve(fd);
            close(fd);
        }
    }
}

static void listener(void *arg)
{
    int server = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in local = {.sin_family=AF_INET, .sin_addr.s_addr=INADDR_ANY, .sin_port=htons(631)};
    if (server < 0 || bind(server,(struct sockaddr *)&local,sizeof(local)) || listen(server,4)) {
        ESP_LOGE("ipp","Port 631 unavailable");
        if (server >= 0) close(server);
        vTaskDelete(NULL);
        return;
    }
    esp_err_t err = announce();
    ESP_LOGI("ipp","Bonjour %s",esp_err_to_name(err));
    portENTER_CRITICAL(&mux);
    ready = true;
    portEXIT_CRITICAL(&mux);
    for (;;) {
        int fd = accept(server,NULL,NULL);
        if (fd < 0) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        struct timeval timeout = {.tv_sec=10};
        setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
        setsockopt(fd,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof(timeout));
        if (!xQueueSend(connections,&fd,0)) close(fd);
    }
}

void printer_start(void)
{
    connections=xQueueCreate(2,sizeof(int));
    if (!connections) return;
    if (xTaskCreate(worker,"ipp-a",18432,NULL,4,NULL)!=pdPASS) return;
    if (xTaskCreate(worker,"ipp-b",18432,NULL,4,NULL)!=pdPASS)
        ESP_LOGW("ipp","Only one receiver available");
    if (xTaskCreate(listener,"ipp",6144,NULL,4,NULL)!=pdPASS)
        ESP_LOGE("ipp","Out of memory");
}
