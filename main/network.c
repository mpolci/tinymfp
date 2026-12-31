#include "ui_language.h"
#include "usb_print.h"
#include "usb_trace.h"
#include "esp_app_format.h"
#include "psa/crypto.h"
#include "ota_digest.h"
#include "sample_digest.h"
#include "ipp.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_https_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "network.h"
#include "tls_store.h"
#include "recovery.h"
#include "preferences.h"
#include "card_probe.h"
#include "spill.h"
#include "device_status.h"
#include "toner.h"
#include "samsung_probe.h"
#include "engine.h"
#include "wake.h"

#define TAG "network"
#define AP_NAME "TinyMFP"
#define JOINED BIT0
#define LOST BIT1

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static net_view_t view = {.mode = "Starting Wi-Fi..."};
static usb_snapshot_t usb;
static EventGroupHandle_t events;
static esp_ip4_addr_t ip;
static char code[9], ap_key[13];

static bool setup;
static unsigned disconnects, last_reason, reconnects, last_outage_ms;
static int64_t offline_since;
static bool had_address;
static uint32_t boot_id;
static preferences_t preferences=DEFAULT_PREFERENCES;

preferences_t preferences_read(void)
{
    portENTER_CRITICAL(&lock);
    preferences_t p=preferences;
    portEXIT_CRITICAL(&lock);
    return p;
}

static void apply_preferences(preferences_t p)
{
    portENTER_CRITICAL(&lock);
    preferences=p;
    portEXIT_CRITICAL(&lock);
}

bool ui_italian;
static esp_err_t nvs_status;

void network_load_settings(void)
{
    nvs_status=nvs_flash_init();
    if (nvs_status!=ESP_OK) return;
    nvs_handle_t h;
    if (nvs_open("tinymfp",NVS_READONLY,&h)!=ESP_OK) return;
    uint8_t language;
    ui_italian=nvs_get_u8(h,"italian",&language)==ESP_OK && language==1;
    if (ui_italian) strcpy(view.mode,"Avvio Wi-Fi...");
    preferences_t p;
    size_t size=sizeof(p);
    if (nvs_get_blob(h,"preferences",&p,&size)==ESP_OK &&
        size==sizeof(p) && preferences_valid(p)) apply_preferences(p);
    nvs_close(h);
}

bool network_online(void)
{
    portENTER_CRITICAL(&lock);
    bool connected=had_address && !offline_since && view.code[0] && !view.key[0];
    portEXIT_CRITICAL(&lock);
    return connected;
}

void network_tick(const usb_snapshot_t *u, net_view_t *v)
{
    portENTER_CRITICAL(&lock);
    usb = *u;
    *v = view;
    portEXIT_CRITICAL(&lock);
}

static void show(const char *mode, const char *address, bool server)
{
    net_view_t next = {0};
    snprintf(next.mode, sizeof(next.mode), "%s", mode);
    snprintf(next.addr, sizeof(next.addr), "%s", address);
    if (server) {
        memcpy(next.fingerprint,tls_info()->fingerprint,sizeof(next.fingerprint));
        if (setup) snprintf(next.key, sizeof(next.key), UI("Wi-Fi password   %s", "Password Wi-Fi   %s"), ap_key);
        snprintf(next.code, sizeof(next.code), UI("Web PIN   %s", "Codice web   %s"), code);
    }
    portENTER_CRITICAL(&lock);
    view = next;
    portEXIT_CRITICAL(&lock);
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        portENTER_CRITICAL(&lock);
        ip = ((ip_event_got_ip_t *)data)->ip_info.ip;
        if (offline_since) {
            last_outage_ms=(unsigned)((esp_timer_get_time()-offline_since)/1000);
            ++reconnects;
            offline_since=0;
        }
        had_address=true;
        portEXIT_CRITICAL(&lock);
        xEventGroupClearBits(events, LOST);
        xEventGroupSetBits(events, JOINED);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        portENTER_CRITICAL(&lock);
        bool lost=had_address && !offline_since;
        if (lost) offline_since=esp_timer_get_time();
        ++disconnects;
        last_reason = ((wifi_event_sta_disconnected_t *)data)->reason;
        portEXIT_CRITICAL(&lock);
        if (lost) job_network_lost();
        xEventGroupClearBits(events, JOINED);
        xEventGroupSetBits(events, LOST);
    }
}

static esp_err_t page(httpd_req_t *req)
{
    extern const char html[] asm("_binary_index_html_start");
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
    const char *body=strstr(html,"<meta charset");
    if (!body) return ESP_FAIL;
    const char *prefix=UI("<!doctype html><html lang=en>", "<!doctype html><html lang=it>");
    if (httpd_resp_sendstr_chunk(req,prefix)!=ESP_OK ||
        httpd_resp_sendstr_chunk(req,body)!=ESP_OK) return ESP_FAIL;
    return httpd_resp_send_chunk(req,NULL,0);
}

// Only the HTTPS server task reads or writes the retry timer.
static bool authorized(httpd_req_t *req)
{
    static int64_t next_try;
    char input[sizeof(code)];
    int64_t now = esp_timer_get_time();
    if (now >= next_try && httpd_req_get_hdr_value_str(req, "X-TinyMFP", input, sizeof(input)) == ESP_OK &&
        strcmp(input, code) == 0) return true;
    if (now >= next_try) next_try = now + 2000000;
    httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, UI("Incorrect PIN. Try again in two seconds.", "Codice errato. Riprova tra due secondi."));
    return false;
}

static void toner_json(char buf[384])
{
    toner_view_t t=toner_view();
    const samsung_status_t *s=t.samsung;
    char details[208]="null";
    if (s) {
        unsigned age=(esp_timer_get_time()-t.measured_us)/1000000;
        snprintf(details,sizeof(details),
            "{\"name\":\"%s\",\"label\":\"%s\",\"code\":\"%s\",\"verified\":%s,\"level\":%u,\"age\":%u}",
            s->name,samsung_label(s),s->code,s->verified?"true":"false",s->level,age);
    }
    snprintf(buf,384,"{\"state\":\"%s\",\"bytes\":%u,\"raw\":[%u,%u,%u,%u,%u,%u,%u,%u],\"samsung\":%s}",
        t.state,t.bytes,t.raw[0],t.raw[1],t.raw[2],t.raw[3],t.raw[4],t.raw[5],t.raw[6],t.raw[7],details);
}

static esp_err_t info(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    usb_snapshot_t s;
    portENTER_CRITICAL(&lock);
    s = usb;
    portEXIT_CRITICAL(&lock);
    char job[240], body[2592], paper[96], toner[384],engine[160];
    toner_json(toner);
    bool present, armed, sample_pair;
    output_status(paper,sizeof(paper),&present,&armed,&sample_pair);
    printer_summary(job, sizeof(job), true);
    job_view_t j=job_view();
    engine_json(engine,sizeof(engine),j.id);
    preferences_t pref=preferences_read();
    portENTER_CRITICAL(&lock);
    unsigned recoveries=reconnects, outage=last_outage_ms;
    portEXIT_CRITICAL(&lock);
    int port=printer_port_status();
    snprintf(body, sizeof(body),
        "{\"paper\":\"%s\",\"present\":%s,\"armed\":%s,\"job\":\"%s\",\"setup\":%s,\"firmware\":\"%s\",\"slot\":\"%s\",\"uptime\":%u,"
        "\"tls_trial\":%s,"
        "\"sample_pair\":%s,\"simulate\":%s,"
        "\"toner\":%s,\"engine\":%s,\"mode\":%u,\"id\":%u,\"state\":%u,\"phase\":\"%s\",\"cancelable\":%s,"
        "\"page\":%u,\"pages\":%u,\"percent\":%u,"
        "\"preferences\":[%u,%u,%u,%u,%u],"
        "\"claims\":%u,\"sends\":%u,\"pages_sent\":%u,\"recent\":%s,\"reconnects\":%u,\"outage_ms\":%u,"
        "\"sd_jobs\":%u,\"sd_bytes\":%u,\"sd_cleanup_errors\":%u,"
        "\"waking\":%s,\"wake\":\"%s\",\"port\":%d,\"device\":\"%s\",\"light\":%u,\"touch\":%s,\"free\":%u,\"host\":\"%s\",\"count\":%u,\"devices\":[\"%s\",\"%s\",\"%s\",\"%s\"]}",
        paper,present?"true":"false",armed?"true":"false",job, setup ? "true" : "false", esp_app_get_description()->version, esp_ota_get_running_partition()->label,
        (unsigned)(esp_timer_get_time()/1000000),tls_trial()?"true":"false",sample_pair?"true":"false",j.simulate?"true":"false",
        toner,engine,(unsigned)output_mode(),(unsigned)j.id,(unsigned)j.state,j.message,
        j.cancelable?"true":"false",(unsigned)j.page,(unsigned)j.total,(unsigned)j.percent,
        pref.version,pref.automatic,pref.normal,pref.dim,pref.off_minutes,
        printer_claims(),printer_sends(),printer_pages_sent(),output_recent()?"true":"false",recoveries,outage,
        spill_verified_jobs(),spill_verified_bytes(),spill_cleanup_errors(),
        wake_active()?"true":"false",wake_message(),port,port_label(port),display_brightness(),touch_online()?"true":"false", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)>>20),
        esp_err_to_name(s.error), s.count, s.devices[0], s.devices[1], s.devices[2], s.devices[3]);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

static bool receive(httpd_req_t *req, void *dest, size_t len)
{
    char *p = dest;
    while (len) {
        int n = httpd_req_recv(req, p, len);
        if (n <= 0) return false;
        p += n;
        len -= n;
    }
    return true;
}

static esp_err_t reject(httpd_req_t *req, const char *reason)
{
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, reason);
    return ESP_FAIL;
}

static esp_err_t refresh_panel(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    display_wake();
    request_port_status();
    toner_refresh();
    return httpd_resp_sendstr(req,UI("Refresh requested.", "Lettura richiesta."));
}

static esp_err_t wake_printer(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    char c;
    if (setup || req->content_len!=1 || !receive(req,&c,1) || c!='1' || !wake_request())
        return reject(req,UI("Pause the queue and wait for the job to finish.", "Metti la coda in pausa e attendi la fine del lavoro."));
    return httpd_resp_sendstr(req,UI("Checking power save mode.", "Controllo del risparmio energetico avviato."));
}

// This key only authorizes fixed numbered samples, singly or in the 01+02
// sequence. It cannot enable unrestricted automatic printing.
static esp_err_t sample_mode(httpd_req_t *req)
{
    char input[65]={0};
    bool ok=SAMPLE_ENABLED && !setup &&
        httpd_req_get_hdr_value_str(req,"X-TinyMFP-Sample",input,sizeof(input))==ESP_OK &&
        strlen(input)==64 && psa_hash_compare(PSA_ALG_SHA_256,(const uint8_t *)input,64,
            sample_digest,sizeof(sample_digest))==PSA_SUCCESS;
    explicit_bzero(input,sizeof(input));
    if (!ok) {
        httpd_resp_send_err(req,HTTPD_403_FORBIDDEN,UI("Access denied", "Accesso negato"));
        return ESP_FAIL;
    }
    char id;
    if (req->content_len!=1 || !receive(req,&id,1) || (id!='A' && id!='I' && (id<'0' || id>'7')) ||
        !job_sample(id=='A'?SAMPLE_PAIR:id=='I'?SAMPLE_OBSERVE:id-'0')) return reject(req,UI("Test unavailable.", "Prova non disponibile."));
    display_wake();
    return httpd_resp_sendstr(req,id=='0'?UI("Test paused", "Prova sospesa"):id=='A'?UI("Automatic test 01+02", "Prova automatica 01+02"):UI("Test enabled for 30 seconds", "Prova autorizzata per 30 secondi"));
}

static esp_err_t print_mode(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    char c;
    if (setup || req->content_len!=1 || !receive(req,&c,1) || c<'0' || c>'2' ||
        !job_set_mode(c-'0')) return reject(req,UI("Queue busy or printer unavailable.", "Coda occupata o stampante non disponibile."));
    display_wake();
    return httpd_resp_sendstr(req,c=='2'?UI("Automatic printing enabled.", "Stampa automatica attiva."):c=='1'?
        UI("One job enabled for 120 seconds.", "Abilitato un lavoro per 120 secondi."):UI("Printing paused.", "Stampa sospesa."));
}

static esp_err_t cancel_job(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    char id[11]={0};
    size_t n=req->content_len;
    if (!n || n>=sizeof(id) || !receive(req,id,n) || strspn(id,"0123456789")!=n ||
        !job_cancel(strtoul(id,NULL,10))) return reject(req,UI("Cannot cancel this job.", "Lavoro non annullabile."));
    return httpd_resp_sendstr(req,UI("Cancellation requested.", "Annullamento richiesto."));
}

static esp_err_t restart(httpd_req_t *req, const char *message)
{
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_sendstr(req, message);
    vTaskDelay(pdMS_TO_TICKS(1200));
    esp_restart();
    return ESP_OK;
}

// Switch languages only on restart so pending job messages, the panel
// and the dashboard always use the same language within a session.
static esp_err_t save_language(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    char lang[2];
    if (req->content_len!=2 || !receive(req,lang,2) ||
        (memcmp(lang,"it",2) && memcmp(lang,"en",2)))
        return reject(req,UI("Invalid language.", "Lingua non valida."));
    if (!job_maintenance(true))
        return reject(req,UI("Pause printing first.", "Sospendi prima la stampa."));
    nvs_handle_t h;
    esp_err_t err=nvs_open("tinymfp",NVS_READWRITE,&h);
    if (err==ESP_OK) {
        err=nvs_set_u8(h,"italian",lang[0]=='i');
        if (err==ESP_OK) err=nvs_commit(h);
        nvs_close(h);
    }
    if (err==ESP_OK)
        return restart(req,UI("Restarting. Reload this page.", "Riavvio in corso. Ricarica la pagina."));
    job_maintenance(false);
    return reject(req,UI("Could not save language.", "Salvataggio lingua non riuscito."));
}

// Body is UTF-8 SSID, one NUL separator, UTF-8 WPA passphrase.
static esp_err_t configure(httpd_req_t *req)
{
    char data[96] = {0};
    size_t len = req->content_len;
    if (len < 10 || len > sizeof(data) || !receive(req, data, len))
        return reject(req, UI("Check the network name and password.", "Controlla nome rete e password."));
    size_t n = strnlen(data, len);
    if (!n || n > 32 || n >= len || len-n-1 < 8 || len-n-1 > 63 ||
        memchr(data+n+1, 0, len-n-1))
        return reject(req, UI("Use WPA2, a 1-32 byte name and an 8-63 byte password.", "Rete WPA2, nome 1-32 byte e password 8-63 byte."));
    nvs_handle_t h;
    if (nvs_open("tinymfp", NVS_READWRITE, &h) != ESP_OK) return reject(req, UI("NVS unavailable.", "NVS non disponibile."));
    esp_err_t err = nvs_set_blob(h, "wifi", data, len);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    explicit_bzero(data, sizeof(data));
    if (err != ESP_OK) return reject(req, UI("Could not save settings.", "Salvataggio non riuscito."));
    return restart(req, UI("Network saved. Check the display for the new address after restart.", "Rete salvata. Leggi il nuovo indirizzo sul display dopo il riavvio."));
}

static esp_err_t save_network(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    if (!job_maintenance(true)) return reject(req,UI("Pause printing and wait for the job to finish.", "Sospendi la stampa e attendi la fine del lavoro."));
    esp_err_t result=configure(req);
    job_maintenance(false);
    return result;
}

// This operation only changes the next boot policy. Never arm a live
// print queue on a settings write. The paired test key cannot use it.
static esp_err_t save_preferences(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    preferences_t next;
    if (setup || req->content_len!=sizeof(next) || !receive(req,&next,sizeof(next)) ||
        !preferences_valid(next)) return reject(req,UI("Invalid settings.", "Impostazioni non valide."));
    if (!job_maintenance(true)) return reject(req,UI("Pause printing and wait for the job to finish.", "Sospendi la stampa e attendi la fine del lavoro."));
    nvs_handle_t h;
    esp_err_t err=nvs_open("tinymfp",NVS_READWRITE,&h);
    if (err==ESP_OK) {
        err=nvs_set_blob(h,"preferences",&next,sizeof(next));
        if (err==ESP_OK) err=nvs_commit(h);
        nvs_close(h);
    }
    if (err==ESP_OK) {
        apply_preferences(next);
        display_wake();
    }
    job_maintenance(false);
    if (err!=ESP_OK) return reject(req,UI("Could not save settings.", "Salvataggio non riuscito."));
    return httpd_resp_sendstr(req,UI("Settings saved. The queue stays paused.", "Impostazioni salvate. La coda resta in pausa."));
}

// The machine credential can read the USB trace and manage OTA.
// The PIN is required for the dashboard, startup policy and Wi-Fi.

static bool ota_authorized(httpd_req_t *req)
{
    char input[65] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-TinyMFP-OTA", input, sizeof(input)) != ESP_OK)
        return authorized(req);
    bool ok = strlen(input) == 64 && psa_hash_compare(PSA_ALG_SHA_256,
        (const uint8_t *)input, 64, ota_digest, sizeof(ota_digest)) == PSA_SUCCESS;
    explicit_bzero(input, sizeof(input));
    if (!ok) httpd_resp_send_err(req, HTTPD_403_FORBIDDEN, UI("Invalid OTA key", "Chiave OTA non valida"));
    return ok;
}

static esp_err_t inspect_toner(httpd_req_t *req)
{
    if (!ota_authorized(req)) return ESP_FAIL;
    char c;
    if (setup || req->content_len!=1 || !receive(req,&c,1) || c!='1' || !toner_request())
        return reject(req,UI("Pause the queue and wait for the Samsung to become available.", "Metti la coda in pausa e attendi che la Samsung sia disponibile."));
    display_wake();
    return httpd_resp_sendstr(req,UI("Status and toner refresh requested.", "Lettura stato e toner richiesta."));
}

static esp_err_t inspect_samsung(httpd_req_t *req)
{
    if (!ota_authorized(req)) return ESP_FAIL;
    char kind,buf[512];
    // The dashboard PIN permits only the two page totals. The job table and
    // capability checks are restricted to the paired machine.
    if (setup || req->content_len!=1 || !receive(req,&kind,1) ||
        (kind!='A' && (!httpd_req_get_hdr_value_len(req,"X-TinyMFP-OTA") || !samsung_request(kind))))
        return reject(req,UI("Operation unavailable", "Operazione non disponibile"));
    int n=samsung_probe(kind,buf,sizeof(buf));
    if (!n) return reject(req,UI("Check the queue and USB port", "Verifica coda e porta USB"));
    if (n<0) return httpd_resp_send_500(req);
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    return httpd_resp_send(req,buf,n);
}

static esp_err_t inspect_card(httpd_req_t *req)
{
    if (!ota_authorized(req)) return ESP_FAIL;
    char c,buf[256];
    if (setup || req->content_len!=1 || !receive(req,&c,1) || c!='1' ||
        !job_maintenance(true)) return reject(req,UI("Pause the queue and wait.", "Metti la coda in pausa e attendi."));
    int n=card_probe(buf,sizeof(buf));
    job_maintenance(false);
    if (n<0 || (size_t)n>=sizeof(buf)) return httpd_resp_send_500(req);
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    return httpd_resp_send(req,buf,n);
}

static esp_err_t usb_trace_info(httpd_req_t *req)
{
    if (!ota_authorized(req)) return ESP_FAIL;
    char *buf=heap_caps_malloc(12288,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    size_t n=buf?trace_json(buf,12288,boot_id):0;
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    esp_err_t err=n?httpd_resp_send(req,buf,n):httpd_resp_send_500(req);
    free(buf);
    return err;
}

static esp_err_t ota_info(httpd_req_t *req)
{
    if (!ota_authorized(req)) return ESP_FAIL;
    const esp_app_desc_t *app = esp_app_get_description();
    char elf[65], body[1824], paper[96], toner[384],engine[160];
    toner_json(toner);
    preferences_t pref=preferences_read();
    bool present, armed;
    output_status(paper,sizeof(paper),&present,&armed,NULL);
    job_view_t j=job_view();
    engine_json(engine,sizeof(engine),j.id);
    portENTER_CRITICAL(&lock);
    unsigned losses = disconnects, reason = last_reason;
    unsigned recovered=reconnects, outage=last_outage_ms;
    portEXIT_CRITICAL(&lock);
    for (unsigned i=0; i<32; ++i) snprintf(elf+2*i,3,"%02x",app->app_elf_sha256[i]);
    snprintf(body,sizeof(body),"{\"firmware\":\"%s\",\"slot\":\"%s\",\"elf\":\"%s\","
        "\"boot\":%u,\"uptime\":%u,\"reset\":%d,\"disconnects\":%u,\"wifi_reason\":%u,"
        "\"reconnects\":%u,\"outage_ms\":%u,"
        "\"claims\":%u,\"sends\":%u,\"pages_sent\":%u,\"paper\":\"%s\",\"job_id\":%u,\"waking\":%s,\"wake\":\"%s\",\"wake_count\":%u,\"ready_ms\":%u,\"wake_ms\":%u,"
        "\"preferences\":[%u,%u,%u,%u,%u],"
        "\"sd_jobs\":%u,\"sd_bytes\":%u,\"sd_cleanup_errors\":%u,"
        "\"toner\":%s,\"engine\":%s,\"diagnostics\":%s,\"page\":%u,\"pages\":%u,\"percent\":%u,"
        "\"psram_min\":%u,\"psram_free\":%u,\"mode\":%u,\"job_state\":%u,\"internal_min\":%u,\"largest_dma\":%u,\"port\":%d,\"touch\":%s,\"taps\":%u,\"light\":%u}",
        app->version,esp_ota_get_running_partition()->label,elf,(unsigned)boot_id,
        (unsigned)(esp_timer_get_time()/1000000),esp_reset_reason(),losses,reason,recovered,outage,
        printer_claims(),printer_sends(),printer_pages_sent(),paper,(unsigned)j.id,wake_active()?"true":"false",wake_message(),wake_count(),wake_first_ready(),wake_elapsed(),
        pref.version,pref.automatic,pref.normal,pref.dim,pref.off_minutes,
        spill_verified_jobs(),spill_verified_bytes(),spill_cleanup_errors(),
        toner,engine,display_diagnostics()?"true":"false",(unsigned)j.page,(unsigned)j.total,(unsigned)j.percent,
        (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
        (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),(unsigned)output_mode(),(unsigned)j.state,
        (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA),
        printer_port_status(),touch_online()?"true":"false",touch_count(),display_brightness());
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, body);
}

static esp_err_t install(httpd_req_t *req)
{
    const esp_partition_t *target = esp_ota_get_next_update_partition(NULL);
    size_t left = req->content_len;
    static uint8_t buf[4096];
    if (!target || left < sizeof(buf) || left > target->size || !receive(req, buf, sizeof(buf)))
        return reject(req, UI("Invalid firmware size.", "Dimensione firmware non valida."));
    // Refuse the Test 01 image: it predates the two-slot partition layout.
    esp_app_desc_t desc;
    memcpy(&desc, buf + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t), sizeof(desc));
    if (buf[0] != ESP_IMAGE_HEADER_MAGIC || desc.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        strncmp(desc.project_name, "tinymfp", sizeof(desc.project_name)) ||
        strncmp(desc.version, "2.", 2))
        return reject(req, UI("Select a 2.x tinymfp.bin built for Guition P4.", "Serve tinymfp.bin della serie 2 per Guition P4."));
    esp_ota_handle_t out;
    esp_err_t err = esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &out);
    if (err != ESP_OK) return reject(req, UI("OTA slot unavailable.", "Slot OTA non disponibile."));
    while (left) {
        size_t n = left < sizeof(buf) ? left : sizeof(buf);
        if ((left != req->content_len && !receive(req, buf, n)) || esp_ota_write(out, buf, n) != ESP_OK) {
            esp_ota_abort(out);
            return reject(req, UI("Transfer interrupted. Slot unchanged.", "Trasferimento interrotto. Nessun cambio di slot."));
        }
        left -= n;
    }
    if (esp_ota_end(out) != ESP_OK || esp_ota_set_boot_partition(target) != ESP_OK)
        return reject(req, UI("Image verification failed.", "Verifica dell'immagine fallita."));
    return restart(req, UI("Firmware verified. Restarting.", "Firmware verificato. Riavvio in corso."));
}

static esp_err_t upgrade(httpd_req_t *req)
{
    if (!ota_authorized(req)) return ESP_FAIL;
    if (!job_maintenance(true)) return reject(req,UI("Pause printing and wait for the job to finish.", "Sospendi la stampa e attendi la fine del lavoro."));
    esp_err_t result=install(req);
    job_maintenance(false);
    return result;
}

// A trial never replaces the confirmed selector on boot. If the browser
// cannot connect with the candidate, a reboot selects the previous pair.
static esp_timer_handle_t trial_timer;
static int64_t trial_until;

static void trial_timeout(void *arg)
{
    esp_restart();
}

static esp_err_t trial_start(void)
{
    if (!job_maintenance(true)) return ESP_ERR_INVALID_STATE;
    const esp_timer_create_args_t args={.callback=trial_timeout,.name="tls-trial"};
    esp_err_t err=esp_timer_create(&args,&trial_timer);
    if (err!=ESP_OK) return err;
    trial_until=esp_timer_get_time()+300000000;
    return esp_timer_start_once(trial_timer,300000000);
}

static esp_err_t certificate_json(httpd_req_t *req,const certificate_info_t *c)
{
    char json[512];
    int seconds=tls_trial()?(int)((trial_until-esp_timer_get_time())/1000000):0;
    snprintf(json,sizeof(json),
        "{\"host\":\"" TLS_HOST "\",\"matches\":%s,\"issuer\":\"%s\","
        "\"start\":\"%s\",\"end\":\"%s\",\"sha256\":\"%s\",\"remaining\":%d}",
        c->matches?"true":"false",c->issuer,c->start,c->end,c->fingerprint,seconds);
    httpd_resp_set_type(req,"application/json");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    return httpd_resp_sendstr(req,json);
}

static esp_err_t certificate_details(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    return certificate_json(req,tls_info());
}

static esp_err_t certificate_download(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    httpd_resp_set_type(req,"application/x-pem-file");
    httpd_resp_set_hdr(req,"Content-Disposition","attachment; filename=tinymfp.pem");
    httpd_resp_set_hdr(req,"Cache-Control","no-store");
    return httpd_resp_sendstr(req,tls_current()->pem);
}

static esp_err_t certificate_change(httpd_req_t *req)
{
    if (!authorized(req)) return ESP_FAIL;
    size_t n=req->content_len;
    if (!n || n>sizeof(identity_t)+12)
        return reject(req,UI("Invalid request size.", "Dimensione non valida."));
    char *body=calloc(1,n+1);
    if (!body) return reject(req,UI("Out of memory", "Memoria insufficiente"));
    bool received=receive(req,body,n);
    bool testing=tls_trial();
    bool locked=received && !testing && job_maintenance(true);
    bool start=false,confirm=false,revert=false,prepared=false;
    certificate_info_t preview;
    if (received && testing) {
        confirm=n==65 && body[0]=='C' && !strcmp(body+1,tls_info()->fingerprint);
        revert=n==1 && body[0]=='R';
    } else if (locked) {
        if (n==65 && body[0]=='T') start=tls_try_staged(body+1);
        else prepared=tls_prepare(body,n,&preview);
    }
    explicit_bzero(body,n+1);
    free(body);
    if (start || revert)
        return restart(req,UI("Restarting. Reload and verify the certificate before signing in.",
                              "Riavvio. Ricarica e verifica il certificato prima di accedere."));
    if (locked) job_maintenance(false);
    if (prepared) return certificate_json(req,&preview);
    if (confirm && esp_timer_stop(trial_timer)==ESP_OK) {
        if (!tls_confirm()) return restart(req,UI("Save failed. Restoring previous certificate.",
                                                "Salvataggio fallito. Ripristino del certificato."));
        job_maintenance(false);
        return httpd_resp_sendstr(req,UI("Certificate confirmed.", "Certificato confermato."));
    }
    if (!testing && !locked) return reject(req,UI("Pause printing and wait.", "Sospendi la stampa e attendi."));
    return reject(req,UI("Certificate not applied. Check the name, dates, key pair and available storage.",
                         "Certificato non applicato. Verifica nome, date, chiave e spazio disponibile."));
}

static esp_err_t start_web(void)
{
    const identity_t *id=tls_current();
    httpd_ssl_config_t cfg=HTTPD_SSL_CONFIG_DEFAULT();
    cfg.servercert=(const uint8_t *)id->pem;
    cfg.servercert_len=strlen(id->pem)+1;
    cfg.prvtkey_pem=(const uint8_t *)id->key;
    cfg.prvtkey_len=strlen(id->key)+1;
    cfg.httpd.stack_size=20480;
    cfg.httpd.max_uri_handlers=19;
    cfg.httpd.lru_purge_enable = true;
    httpd_handle_t http;
    esp_err_t err = httpd_ssl_start(&http, &cfg);
    if (err != ESP_OK) return err;
    const httpd_uri_t routes[] = {
        {.uri="/", .method=HTTP_GET, .handler=page},
        {.uri="/certificate", .method=HTTP_GET, .handler=certificate_details},
        {.uri="/certificate", .method=HTTP_POST, .handler=certificate_change},
        {.uri="/certificate.pem", .method=HTTP_GET, .handler=certificate_download},
        {.uri="/status", .method=HTTP_GET, .handler=info},
        {.uri="/cancel", .method=HTTP_POST, .handler=cancel_job},
        {.uri="/sample", .method=HTTP_POST, .handler=sample_mode},
        {.uri="/wake", .method=HTTP_POST, .handler=wake_printer},
        {.uri="/refresh", .method=HTTP_POST, .handler=refresh_panel},
        {.uri="/paper", .method=HTTP_POST, .handler=print_mode},
        {.uri="/preferences", .method=HTTP_POST, .handler=save_preferences},
        {.uri="/language", .method=HTTP_POST, .handler=save_language},
        {.uri="/wifi", .method=HTTP_POST, .handler=save_network},
        {.uri="/samsung-probe", .method=HTTP_POST, .handler=inspect_samsung},
        {.uri="/card-probe", .method=HTTP_POST, .handler=inspect_card},
        {.uri="/toner", .method=HTTP_POST, .handler=inspect_toner},
        {.uri="/usb-trace", .method=HTTP_GET, .handler=usb_trace_info},
        {.uri="/ota", .method=HTTP_GET, .handler=ota_info},
        {.uri="/ota", .method=HTTP_POST, .handler=upgrade},
    };
    for (unsigned i = 0; i < sizeof(routes)/sizeof(routes[0]); ++i) {
        err = httpd_register_uri_handler(http, &routes[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

static bool saved_network(wifi_config_t *station)
{
    char data[96];
    size_t size = sizeof(data);
    nvs_handle_t h;
    if (nvs_open("tinymfp", NVS_READONLY, &h) != ESP_OK) return false;
    esp_err_t err = nvs_get_blob(h, "wifi", data, &size);
    nvs_close(h);
    if (err != ESP_OK) return false;
    size_t n = strnlen(data, size);
    if (!n || n > 32 || n >= size || size-n-1 > 63 || size-n-1 < 8) return false;
    memcpy(station->sta.ssid, data, n);
    memcpy(station->sta.password, data+n+1, size-n-1);
    station->sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    explicit_bzero(data, sizeof(data));
    return true;
}

#define CHECK_NET(call) do { esp_err_t e = (call); if (e != ESP_OK) { \
    ESP_LOGE(TAG, "%s: %s", #call, esp_err_to_name(e)); return e; } } while (0)

static esp_err_t launch(void)
{
    boot_id = esp_random();
    CHECK_NET(nvs_status);
    CHECK_NET(tls_load());
    if (tls_trial()) CHECK_NET(trial_start());
    CHECK_NET(esp_netif_init());
    CHECK_NET(esp_event_loop_create_default());
    events = xEventGroupCreate();
    if (!events) return ESP_ERR_NO_MEM;
    esp_netif_create_default_wifi_ap();
    esp_netif_create_default_wifi_sta();
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    CHECK_NET(esp_wifi_init(&init));
    CHECK_NET(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    CHECK_NET(esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_DISCONNECTED, on_event, NULL));
    CHECK_NET(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL));
    snprintf(code, sizeof(code), "%08u", (unsigned)(esp_random() % 100000000));
    wifi_config_t station = {0};
    if (saved_network(&station)) {
        show(UI("Connecting to Wi-Fi...", "Connessione Wi-Fi..."), UI("2.4 GHz network", "Rete a 2,4 GHz"), false);
        CHECK_NET(esp_wifi_set_mode(WIFI_MODE_STA));
        CHECK_NET(esp_wifi_set_config(WIFI_IF_STA, &station));
        explicit_bzero(&station, sizeof(station));
        CHECK_NET(esp_wifi_start());
        bool serving = false;
        int64_t deadline = esp_timer_get_time() + 30000000;
        unsigned failures=0;
        while (retry_station(serving,esp_timer_get_time(),deadline)) {
            xEventGroupClearBits(events, LOST);
            esp_wifi_connect();
            EventBits_t bits = xEventGroupWaitBits(events, JOINED | LOST, pdTRUE, pdFALSE, pdMS_TO_TICKS(12000));
            if (bits & JOINED) {
                if (!serving) {
                    // Cold boot only. Software resets, including OTA and Wi-Fi
                    // recovery, must not restart a suspended queue.
                    if (start_automatic(preferences_read(),printer_port_status(),
                                        esp_reset_reason()==ESP_RST_POWERON))
                        job_set_mode(PAPER_AUTO);
                    CHECK_NET(start_web());
                    printer_start();
                    serving = true;
                }
                while (bits & JOINED) {
                    esp_ip4_addr_t addr;
                    portENTER_CRITICAL(&lock);
                    addr = ip;
                    portEXIT_CRITICAL(&lock);
                    char url[48];
                    snprintf(url, sizeof(url), "https://" IPSTR, IP2STR(&addr));
                    show(UI("Wi-Fi connected", "Wi-Fi connesso"), url, true);
                    ESP_LOGI(TAG, "Web ready %s", url);
                    bits = xEventGroupWaitBits(events, JOINED | LOST, pdTRUE, pdFALSE, portMAX_DELAY);
                }
                show(UI("Reconnecting to Wi-Fi...", "Riconnessione Wi-Fi..."), "", false);
                failures=0;
            } else if (failures<6) ++failures;
            vTaskDelay(pdMS_TO_TICKS(retry_delay_ms(serving,failures)));
        }
        // Only a failed initial join can reach the setup AP. Do not reboot
        // an established printer in the middle of a USB or microSD job.
        CHECK_NET(esp_wifi_stop());
    }
    setup = true;
    snprintf(ap_key, sizeof(ap_key), "%06X%06X", (unsigned)(esp_random() & 0xffffff),
             (unsigned)(esp_random() & 0xffffff));
    wifi_config_t ap = {.ap = {.ssid = AP_NAME, .max_connection = 2,
        .channel = 6, .authmode = WIFI_AUTH_WPA2_PSK}};
    memcpy(ap.ap.password, ap_key, strlen(ap_key));
    CHECK_NET(esp_wifi_set_mode(WIFI_MODE_AP));
    CHECK_NET(esp_wifi_set_config(WIFI_IF_AP, &ap));
    CHECK_NET(esp_wifi_start());
    CHECK_NET(start_web());
    show("Wi-Fi   " AP_NAME, "https://192.168.4.1", true);
    ESP_LOGI(TAG, "AP " AP_NAME " active, HTTPS ready");
    return ESP_OK;
}

static void task(void *arg)
{
    esp_err_t err = launch();
    if (err!=ESP_OK && tls_trial()) esp_restart();
    if (err != ESP_OK) show(UI("Network error", "Errore di rete"), esp_err_to_name(err), false);
    vTaskDelete(NULL);
}

void network_start(void)
{
    if (xTaskCreate(task, "network", 20480, NULL, 4, NULL) != pdPASS)
        show(UI("Network error", "Errore di rete"), UI("Out of memory", "Memoria insufficiente"), false);
}
