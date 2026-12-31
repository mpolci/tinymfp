#include "ui_language.h"
#include "usb_print.h"
#include "usb_trace.h"
// One raster engine and two IPP workers. Only the enabled print path may access USB.
#include "ipp.h"
#include "measure.h"
#include "device_status.h"
#include "toner.h"
#include <pthread.h>
#include <stdatomic.h>
#ifdef ESP_PLATFORM
#include "display.h"
#include "esp_heap_caps.h"
#else
static void display_wake(void) {}
#endif
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
static uint32_t seconds(void) { return esp_timer_get_time()/1000000; }
#else
static uint32_t seconds(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)t.tv_sec; }
#endif

#define URI "ipp://" P4_HOST ".local:631/ipp/print"
#define A4 "iso_a4_210x297mm"
#define LIMIT (256u * 1024 * 1024)
#define ARRAY_LEN(x) (sizeof(x)/sizeof((x)[0]))
static uint16_t u16(const uint8_t *p) { return (p[0]<<8) | p[1]; }
static uint32_t u32(const uint8_t *p) { return ((uint32_t)u16(p)<<16) | u16(p+2); }
static void put32(uint8_t *p, uint32_t n) { p[0]=n>>24; p[1]=n>>16; p[2]=n>>8; p[3]=n; }

static bool send_all(int fd,const void *ptr,size_t n)
{
    const uint8_t *p=ptr;
    while (n) {
        ssize_t m=send(fd,p,n,0);
        if (m<=0) return false;
        p+=m; n-=m;
    }
    return true;
}

// CUPS uses both fixed-length and chunked HTTP/1.1 requests.
typedef struct {
    int fd;
    uint8_t buf[4096];
    size_t pos, size, left, total;
    uint32_t start;
    uint64_t recv_us;
    bool raster;
    bool chunked, chunk_crlf, end;
} stream_t;
// Two independent HTTP sessions share one raster engine. The second can
// query status or cancel while the first is blocked reading an IPP document.
typedef struct {
    stream_t stream;
    uint8_t reply[8192];
    size_t len;
    bool full, simulate;
} session_t;
static _Thread_local session_t *session;
#define in (session->stream)
#define response (session->reply)
#define used (session->len)
#define overflow (session->full)
#define SIM_URI "ipp://" P4_HOST ".local:631/ipp/simulate"
static pthread_mutex_t jobs=PTHREAD_MUTEX_INITIALIZER;
static job_view_t view={.message=""};
static uint32_t seq,created;
static atomic_uint delivered_pages;
unsigned printer_pages_sent(void) { return delivered_pages; }
static bool job_mono,maintenance;
static atomic_bool canceled;
static bool interrupted;

static bool busy(void) { return view.state==3 || view.state==5; }
static void expire(void)
{
    if (view.state==3 && seconds()-created>90) {
        view.state=8;
        view.cancelable=false;
        view.message=UI("Document not received", "Documento non ricevuto");
    }
}

job_view_t job_view(void)
{
    pthread_mutex_lock(&jobs);
    expire();
    job_view_t result=view;
    if (!result.id) result.message=UI("Waiting", "In attesa");
    pthread_mutex_unlock(&jobs);
    return result;
}

bool job_sample(unsigned id)
{
    pthread_mutex_lock(&jobs);
    expire();
    bool ok=!busy() && !maintenance && output_sample(id);
    pthread_mutex_unlock(&jobs);
    return ok;
}

bool job_set_mode(unsigned mode)
{
    pthread_mutex_lock(&jobs);
    expire();
    bool ok=!busy() && !maintenance && output_mode_set(mode);
    pthread_mutex_unlock(&jobs);
    return ok;
}

// A panel hold requests one explicit transition, never a blind toggle.
// Recheck the displayed job and mode under the same lock as IPP and OTA.
bool job_panel_mode(bool enable,uint32_t displayed_job)
{
    pthread_mutex_lock(&jobs);
    expire();
    bool ok=!busy() && !maintenance && view.id==displayed_job &&
            output_mode()==(enable?PAPER_PAUSED:PAPER_AUTO) &&
            output_mode_set(enable?PAPER_AUTO:PAPER_PAUSED);
    pthread_mutex_unlock(&jobs);
    return ok;
}

bool job_maintenance(bool enable)
{
    pthread_mutex_lock(&jobs);
    expire();
    bool ok=!enable || (!busy() && !maintenance && output_mode()==PAPER_PAUSED);
    if (ok) maintenance=enable;
    pthread_mutex_unlock(&jobs);
    return ok;
}

// An idle sample never closes the IPP queue. Any new job must wait for its
// own fresh EP0 port status before its first USB write.
bool job_usb_idle(void)
{
    pthread_mutex_lock(&jobs);
    expire();
    bool idle=!busy() && !maintenance;
    pthread_mutex_unlock(&jobs);
    return idle;
}

static bool cancel_locked(uint32_t id)
{
    if (!view.cancelable || view.id!=id) return false;
    canceled=true;
    view.cancelable=false;
    view.message=UI("Canceling", "Annullamento in corso");
    if (view.state==3) {
        view.state=7;
        view.message=UI("Canceled", "Annullato");
    }
    return true;
}

// Called on a real link loss, not an unsuccessful initial Wi-Fi attempt.
// Under the same mutex as allow_send(), establish whether USB has begun.
// Never truncate a committed document; inhibit automatic acceptance of a
// possible client retry when the delivery acknowledgement may be lost.
void job_network_lost(void)
{
    pthread_mutex_lock(&jobs);
    bool physical=busy() && !view.simulate;
    if (busy() && view.cancelable) {
        interrupted=true;
        canceled=true;
        view.cancelable=false;
        if (view.state==3) view.state=8;
        view.message=UI("Wi-Fi disconnected", "Wi-Fi interrotto");
    }
    output_network_lost(physical);
    pthread_mutex_unlock(&jobs);
}

bool job_cancel(uint32_t id)
{
    pthread_mutex_lock(&jobs);
    expire();
    bool ok=cancel_locked(id);
    pthread_mutex_unlock(&jobs);
    return ok;
}

static bool refill(void)
{
    if (in.pos < in.size) return true;
    // 10 s of socket inactivity is enforced separately by the listener.
    if (seconds()-in.start>(in.raster?1800u:30u)) return false;
    uint64_t t=micros();
    ssize_t n=recv(in.fd,in.buf,sizeof(in.buf),0);
    in.recv_us+=micros()-t;
    if (n<=0) return false;
    in.pos=0; in.size=n;
    return true;
}

static bool line(char *out,size_t cap)
{
    size_t i=0;
    while (i+1<cap && refill()) {
        char c=in.buf[in.pos++];
        if (c=='\n' && i && out[i-1]=='\r') { out[i-1]=0; return true; }
        if (!c || c=='\n') return false;
        out[i++]=c;
    }
    return false;
}

static bool headers(void)
{
    char l[1024];
    if (!line(l,sizeof(l))) return false;
    session->simulate=!strcmp(l,"POST /ipp/simulate HTTP/1.1") || !strcmp(l,"POST /ipp/simulate HTTP/1.0");
    if (!session->simulate && strcmp(l,"POST /ipp/print HTTP/1.1") &&
        strcmp(l,"POST /ipp/print HTTP/1.0")) return false;
    bool length=false, expect=false, ipp=false;
    for (unsigned i=0;i<48;i++) {
        if (!line(l,sizeof(l))) return false;
        if (!l[0]) {
            if (!ipp || length==in.chunked) return false;
            static const char ack[]="HTTP/1.1 100 Continue\r\n\r\n";
            return !expect || send_all(in.fd,ack,sizeof(ack)-1);
        }
        char *v=strchr(l,':');
        if (!v) return false;
        *v++=0;
        v+=strspn(v," \t");
        if (!strcasecmp(l,"Content-Length")) {
            if (length || !*v || strspn(v,"0123456789")!=strlen(v)) return false;
            unsigned long n=strtoul(v,NULL,10);
            if (n<9 || n>LIMIT) return false;
            length=true; in.left=n;
        } else if (!strcasecmp(l,"Transfer-Encoding")) {
            if (strcasecmp(v,"chunked") || in.chunked) return false;
            in.chunked=true;
        } else if (!strcasecmp(l,"Expect")) expect=!strcasecmp(v,"100-continue");
        else if (!strcasecmp(l,"Content-Type")) ipp=!strcasecmp(v,"application/ipp");
    }
    return false;
}

static bool next_chunk(void)
{
    char l[128];
    if (in.chunk_crlf && (!line(l,sizeof(l)) || *l)) return false;
    if (!line(l,sizeof(l))) return false;
    size_t digits=strspn(l,"0123456789abcdefABCDEF");
    if (!digits || digits>8 || (l[digits] && l[digits]!=';')) return false;
    unsigned long n=strtoul(l,NULL,16);
    if (n>LIMIT-in.total) return false;
    in.left=n;
    in.chunk_crlf=true;
    if (!n) {
        for (int i=0;i<16;i++) {
            if (!line(l,sizeof(l))) return false;
            if (!*l) { in.end=true; return true; }
        }
        return false;
    }
    return true;
}

static int read_body(void *dest,size_t cap)
{
    if (in.end) return 0;
    if (!in.left && in.chunked && !next_chunk()) return -1;
    if (!in.left) return 0;
    if (!refill()) return -1;
    size_t n=in.size-in.pos;
    if (n>in.left) n=in.left;
    if (n>cap) n=cap;
    if (dest) memcpy(dest,in.buf+in.pos,n);
    in.pos+=n; in.left-=n; in.total+=n;
    return (int)n;
}

static bool take(void *dest,size_t size)
{
    uint8_t *p=dest;
    while (size) {
        int n=read_body(p,size);
        if (n<=0) return false;
        if (p) p+=n;
        size-=n;
    }
    return true;
}

// One decoded row, including when a run represents 256 identical scanlines.
static bool raster_rows(print_info_t *p,qpdl_t *q,uint8_t *row,bool force_mono)
{
    uint8_t h[32];
    size_t start=in.total;
    if (!take(h,12) || memcmp(h,"UNIRAST\0",8)) return false;
    uint32_t declared=u32(h+8);
    for (;;) {
        int first=read_body(h,1);
        if (!first) break;
        if (first<0 || !take(h+1,31) || p->pages>=1000) return false;
        uint32_t w=u32(h+12), height=u32(h+16), dpi=u32(h+20);
        if (!qpdl_start(q,w,height,dpi,force_mono?1:h[0]/8)) return false;
        if (!((h[0]==8 && h[1]==0) || (h[0]==24 && h[1]==1))) return false;
        if (!p->pages) { p->width=w; p->height=height; p->dpi=dpi; p->bits=h[0]; }
        p->rgb |= h[1]==1;
        for (uint32_t y=0;y<height;) {
            if (canceled || seconds()-in.start>1800u) return false;
            uint8_t repeat;
            if (!take(&repeat,1)) return false;
            y+=(unsigned)repeat+1;
            if (y>height) return false;
            uint32_t x=0;
            while (x<w) {
                uint8_t run;
                if (!take(&run,1)) return false;
                unsigned channels=h[0]/8;
                if (run==128) {
                    memset(row+x*channels,255,(w-x)*channels);
                    break;
                }
                unsigned pixels=run<128 ? run+1 : 257-run;
                uint8_t *ptr=row+x*channels;
                if (pixels>w-x || !take(ptr,(run<128 ? 1 : pixels)*channels)) return false;
                if (run<128) {
                    if (channels==1) memset(ptr,*ptr,pixels);
                    else for (unsigned i=1;i<pixels;i++) memcpy(ptr+i*channels,ptr,channels);
                }
                x+=pixels;
            }
            if (force_mono && h[0]==24) {
                for (unsigned j=0;j<w;j++)
                    row[j]=(77*row[3*j]+150*row[3*j+1]+29*row[3*j+2]+128)>>8;
            }
            if (!qpdl_row(q,row,(unsigned)repeat+1)) return false;
            if (y==1u+repeat || y==height || (y>>7)!=((y-repeat-1)>>7)) {
                pthread_mutex_lock(&jobs);
                view.page=p->pages+1;
                view.total=declared<=1000?declared:0;
                view.percent=y*100/height;
                pthread_mutex_unlock(&jobs);
            }
        }
        if (!qpdl_end_page(q)) return false;
        ++p->pages;
    }
    p->bytes=in.total-start;
    return p->pages && (!declared || declared==0xffffffff || declared==p->pages);
}

// Called without the spool lock. Serialize the final cancellation check
// with Cancel-Job and close the window before the first document byte.
static bool allow_send(bool commit)
{
    if (!commit) return !canceled;
    pthread_mutex_lock(&jobs);
    bool ok=!canceled;
    view.cancelable=false;
    if (ok) view.message=UI("Sending over USB", "Invio USB");
    pthread_mutex_unlock(&jobs);
    return ok;
}

static unsigned raster(print_info_t *p,bool force_mono,chart_t calibration)
{
    uint64_t t=micros();
    in.raster=true;
    in.recv_us=0;
    spool_t spool={.simulate=session->simulate};
    if (!session->simulate) {
        output_begin(&spool);
        if (!spool.target.endpoint) return 0x0506;
        // A custom job attribute alone never switches normal printing.
        // The paired sample authorization and exact final QPDL are required.
        chart_t permitted=spool.sample==SAMPLE_ABC?CHART_ABC:
                          spool.sample==SAMPLE_BDC?CHART_BDC:
                          spool.sample==SAMPLE_DED?CHART_DED:CHART_NONE;
        if (calibration!=permitted) {
            output_finish(&spool,false);
            return 0x040b;
        }
    }
    p->physical=spool.target.endpoint!=0;
    qpdl_t *q=qpdl_new(output_bytes,&spool);
    if (calibration) qpdl_calibration(q,calibration);
    uint8_t *row=malloc(4964*3);
    const char *header;
    bool ok=q && row && raster_rows(p,q,row,force_mono) && qpdl_finish(q,&p->output,&header)
        && output_prefix(&spool,header,&p->output.crc) && spool.size==p->output.bytes;
    uint64_t encoded=micros();
    unsigned error=(spool.storage_error || spool.too_large)?0x0408:(spool.no_memory || !q || !row || qpdl_out_of_memory(q))?0x0500:ok?0:0x0411;
    free(row);
    qpdl_delete(q);
    pthread_mutex_lock(&jobs);
    if (canceled) error=0x0508;
    if (!error && p->physical) {
        spool.allow_send=allow_send;
        view.message=UI("Preparing USB", "Preparazione USB");
    } else view.cancelable=false;
    pthread_mutex_unlock(&jobs);
    if (p->physical) USB_EVENT("job",p->id,spool.size);
    bool sent=output_finish(&spool,!error);
    if (p->physical && sent) delivered_pages+=p->pages;
    if (p->physical) USB_EVENT("job_end",p->id,sent);
    if (!sent && !error) error=canceled?0x0508:0x0504;
    uint64_t finished=micros();
    p->elapsed_ms=(finished-t)/1000;
    p->receive_ms=in.recv_us/1000;
    p->render_ms=(encoded-t-in.recv_us)/1000;
    p->usb_ms=p->physical?(finished-encoded)/1000:0;
    return error;
}

enum { PRINT=2, VALIDATE=4, CREATE=5, SEND=6, CANCEL=8, JOB=9, JOBS=10, PRINTER=11 };
enum { INT=0x21, BOOL=0x22, ENUM=0x23, OCTETS=0x30, RES=0x32, RANGE=0x33, COLLECTION=0x34, TEXT_LANG=0x35,
       END_COLLECTION=0x37, TEXT=0x41, NAME=0x42, KEY=0x44, URL=0x45, CHARSET=0x47,
       LANG=0x48, MIME=0x49, MEMBER=0x4a };
typedef struct {
    uint8_t hdr[8];
    uint32_t id;
    bool bad_format, bad_compression, bad_media, completed, mono;
    chart_t calibration;
} request_t;

static bool attributes(request_t *q)
{
    if (!take(q->hdr,8)) return false;
    char name[256]={0},value[256];
    while (in.total<65536) {
        uint8_t tag,len[2];
        if (!take(&tag,1)) return false;
        if (tag==3) return true;
        if (tag<16) { name[0]=0; continue; }
        if (!take(len,2)) return false;
        unsigned n=u16(len);
        if (n>=sizeof(name)) return false;
        if (n) {
            if (!take(name,n)) return false;
            name[n]=0;
        }
        if (!take(len,2)) return false;
        n=u16(len);
        if (n>=sizeof(value)) {
            if (!take(NULL,n)) return false;
            continue;
        }
        if (!take(value,n)) return false;
        value[n]=0;
        if (!strcmp(name,"job-id") && n==4) q->id=u32((uint8_t*)value);
        if (!strcmp(name,"job-uri")) {
            char *slash=strrchr(value,'/');
            if (slash) q->id=strtoul(slash+1,NULL,10);
        }
        if (!strcmp(name,"document-format") && strcmp(value,"image/urf") &&
            strcmp(value,"application/octet-stream")) q->bad_format=true;
        if (!strcmp(name,"x-tinymfp-calibration")) {
            if (tag!=KEY || n!=3 || q->calibration) return false;
            if (!memcmp(value,"abc",3)) q->calibration=CHART_ABC;
            else if (!memcmp(value,"bdc",3)) q->calibration=CHART_BDC;
            else if (!memcmp(value,"ded",3)) q->calibration=CHART_DED;
            else return false;
        }
        if (!strcmp(name,"compression") && strcmp(value,"none")) q->bad_compression=true;
        if (!strcmp(name,"media") && strcmp(value,A4) && strcasecmp(value,"A4")) q->bad_media=true;
        if (!strcmp(name,"print-color-mode") &&
            (!strcmp(value,"monochrome") || !strcmp(value,"process-monochrome"))) q->mono=true;
        if (!strcmp(name,"which-jobs") && !strcmp(value,"completed")) q->completed=true;
    }
    return false;
}


static void append(const void *src,size_t n)
{
    if (n>sizeof(response)-used) { overflow=true; return; }
    if (n) memcpy(response+used,src,n);
    used+=n;
}
static void byte(uint8_t v) { append(&v,1); }
static void field(const void *src,size_t n) { byte(n>>8); byte(n); append(src,n); }
static void attr(int t,const char *name,const void *data,size_t n)
{
    byte(t); field(name,strlen(name)); field(data,n);
}
static void str(int t,const char *name,const char *s) { attr(t,name,s,strlen(s)); }
static void number(int t,const char *name,uint32_t v)
{
    uint8_t b[4]; put32(b,v); attr(t,name,b,4);
}
static void flag(const char *name,uint8_t v) { attr(BOOL,name,&v,1); }
static void resolution(const char *name,unsigned dpi)
{
    uint8_t b[9]; put32(b,dpi); put32(b+4,dpi); b[8]=3;
    attr(RES,name,b,9);
}
static void media(const char *name)
{
    attr(COLLECTION,name,NULL,0);
    str(MEMBER,"","media-size");
    attr(COLLECTION,"",NULL,0);
    str(MEMBER,"","x-dimension"); number(INT,"",21000);
    str(MEMBER,"","y-dimension"); number(INT,"",29700);
    attr(END_COLLECTION,"",NULL,0);
    str(MEMBER,"","media-size-name"); str(KEY,"",A4);
    static const char *margins[]={"media-top-margin","media-bottom-margin","media-left-margin","media-right-margin"};
    for (unsigned i=0;i<ARRAY_LEN(margins);i++) {
        str(MEMBER,"",margins[i]); number(INT,"",500);
    }
    attr(END_COLLECTION,"",NULL,0);
}

static unsigned admission(void)
{
    if (maintenance || busy()) return 0x0507;
    if (session->simulate) return 0;
    if (output_mode()==PAPER_PAUSED) return 0x0506;
    int port=printer_port_status();
    return (port==PORT_MISSING || port_fault(port))?0x0504:0;
}

// All sets have the same K,C,M,Y order. Keep the four values of each
// attribute contiguous; continuation values must have zero-length names.
static void supplies(const uint8_t levels[4])
{
    static const char *const color[]={"black","cyan","magenta","yellow"};
    static const char *const rgb[]={"#000000","#00FFFF","#FF00FF","#FFFF00"};
    const char *const name[]={UI("Black CLT-K406S", "Nero CLT-K406S"),UI("Cyan CLT-C406S", "Ciano CLT-C406S"),
                                     "Magenta CLT-M406S",UI("Yellow CLT-Y406S", "Giallo CLT-Y406S")};
    // CUPS extensions consumed by the macOS IPP backend.
    for (int i=0;i<4;i++) str(NAME,i?"":"marker-colors",rgb[i]);
    for (int i=0;i<4;i++) str(NAME,i?"":"marker-names",name[i]);
    for (int i=0;i<4;i++) str(KEY,i?"":"marker-types","toner-cartridge");
    for (int i=0;i<4;i++) number(INT,i?"":"marker-levels",levels[i]);
    // PWG 5100.13-2023 §§6.6.11–12. No serial numbers or inferred thresholds.
    for (int i=0;i<4;i++) {
        char supply[128];
        int n=snprintf(supply,sizeof(supply),
            "type=tonerCartridge;maxcapacity=100;level=%u;colorantname=%s;"
            "class=supplyThatIsConsumed;unit=percent;",(unsigned)levels[i],color[i]);
        if (n<0 || (size_t)n>=sizeof(supply)) { overflow=true; return; }
        attr(OCTETS,i?"":"printer-supply",supply,(size_t)n);
    }
    for (int i=0;i<4;i++) {
        const char *key=i?"":"printer-supply-description";
        size_t n=strlen(name[i]);
        byte(TEXT_LANG); field(key,strlen(key));
        byte((6+n)>>8); byte(6+n); // Two 16-bit lengths and a language code.
        field(UI("en", "it"),2); field(name[i],n);
    }
    str(URL,"printer-supply-info-uri","https://" P4_HOST ".local/#device");
}

// Only verified model-specific observations enter standard printer state.
// An error reason requires 'stopped' (RFC 8011 §5.4.12), independently of
// whether the queue accepts jobs. Class faults and active jobs take priority.
static void printer_state(void)
{
    int port=printer_port_status();
    bool paused=!session->simulate && output_mode()==PAPER_PAUSED;
    bool fault=!session->simulate && (port==PORT_MISSING || port_fault(port));
    toner_view_t t={0};
#if defined(ESP_PLATFORM) || defined(TEST_IPP_SAMSUNG)
    if (!session->simulate && port!=PORT_MISSING) t=toner_view();
#endif
    const samsung_status_t *s=t.samsung;
    const char *reason=NULL;
    bool intervention=false,printing=false;
    if (!busy() && !maintenance && !fault && s && s->verified) {
        if (!strcmp(s->name,"Printing")) printing=!paused;
        else if (!strcmp(s->name,"PowerSave")) reason="standby-report";
        else if (!strcmp(s->name,"Warmingup")) reason="subunit-warming-up-report";
        else if (!strcmp(s->name,"FirstPaperEmpty")) { reason="media-empty-error"; intervention=true; }
        else if (!strcmp(s->name,"FrontCoverOpen")) { reason="door-open-error"; intervention=true; }
    }
    bool stopped=maintenance || paused || fault || intervention;
    // Engine activity may outlast the IPP job. Do not reopen it or block the queue.
    number(ENUM,"printer-state",(busy() || printing)?4:stopped?5:3);
    const char *base=busy()?"none":fault?(port>=0 && (port&32)?"media-empty-error":"other-error"):
                     maintenance || paused?"paused":NULL;
    str(KEY,"printer-state-reasons",base?base:reason?reason:"none");
    if (base && reason) str(KEY,"",reason);
    const char *msg=busy()?view.message:maintenance?UI("Updating", "Aggiornamento"):
        session->simulate?UI("Simulation without paper", "Simulazione senza carta"):fault?port_label(port):
        intervention?samsung_label(s):paused?UI("Enable printing on the web dashboard", "Abilitare la stampa nella pagina web"):
        s && s->verified?samsung_label(s):port_label(port);
    str(TEXT,"printer-state-message",msg);
    flag("printer-is-accepting-jobs",admission()==0);
    if (t.valid) supplies(t.raw+4);
}

static void printer_attributes(void)
{
    byte(4);
    str(URL,"printer-uri-supported",session->simulate?SIM_URI:URI);
    str(KEY,"uri-security-supported","none");
    str(KEY,"uri-authentication-supported","none");
    str(NAME,"printer-name",PRINTER_NAME);
    str(TEXT,"printer-info",PRINTER_NAME);
    str(TEXT,"printer-make-and-model","Guition P4 Virtual Color Printer");
    str(TEXT,"printer-location",session->simulate?UI("TinyMFP - simulation", "TinyMFP - simulazione"):"TinyMFP - CLP-365 USB");
    str(URL,"printer-more-info","https://" P4_HOST ".local/");
    str(KEY,"ipp-versions-supported","1.1"); str(KEY,"","2.0");
    static const int ops[]={PRINT,VALIDATE,CREATE,SEND,CANCEL,JOB,JOBS,PRINTER};
    for (unsigned i=0;i<ARRAY_LEN(ops);i++) number(ENUM,i?"":"operations-supported",ops[i]);
    str(CHARSET,"charset-configured","utf-8"); str(CHARSET,"charset-supported","utf-8");
    str(LANG,"natural-language-configured",UI("en", "it")); str(LANG,"generated-natural-language-supported",UI("en", "it"));
    str(MIME,"document-format-default","image/urf");
    str(MIME,"document-format-supported","image/urf");
    str(KEY,"compression-supported","none");
    str(KEY,"urf-supported","V1.4"); str(KEY,"","W8"); str(KEY,"","SRGB24");
    str(KEY,"","RS300-600"); str(KEY,"","DM1");
    flag("color-supported",1);
    str(KEY,"print-color-mode-default","color");
    str(KEY,"print-color-mode-supported","monochrome"); str(KEY,"","color");
    str(KEY,"sides-default","one-sided"); str(KEY,"sides-supported","one-sided");
    str(KEY,"media-supported",A4); str(KEY,"media-default",A4); str(KEY,"media-ready",A4);
    str(KEY,"media-col-supported","media-size"); str(KEY,"","media-size-name");
    str(KEY,"","media-top-margin"); str(KEY,"","media-bottom-margin");
    str(KEY,"","media-left-margin"); str(KEY,"","media-right-margin");
    number(INT,"media-top-margin-supported",500); number(INT,"media-bottom-margin-supported",500);
    number(INT,"media-left-margin-supported",500); number(INT,"media-right-margin-supported",500);
    media("media-col-default"); media("media-col-ready"); media("media-col-database");
    attr(COLLECTION,"media-size-supported",NULL,0);
    str(MEMBER,"","x-dimension"); number(INT,"",21000);
    str(MEMBER,"","y-dimension"); number(INT,"",29700);
    attr(END_COLLECTION,"",NULL,0);
    resolution("printer-resolution-default",600);
    resolution("printer-resolution-supported",300); resolution("",600);
    number(ENUM,"print-quality-default",4); number(ENUM,"print-quality-supported",4);
    number(INT,"copies-default",1);
    attr(RANGE,"copies-supported",(uint8_t[]){0,0,0,1,0,0,0,1},8);
    number(ENUM,"orientation-requested-default",3);
    number(ENUM,"orientation-requested-supported",3); number(ENUM,"",4); number(ENUM,"",5); number(ENUM,"",6);
    flag("multiple-document-jobs-supported",0);
    str(KEY,"job-creation-attributes-supported","media"); str(KEY,"","media-col");
    str(KEY,"","print-color-mode"); str(KEY,"","sides"); str(KEY,"","printer-resolution");
    printer_state();
    number(INT,"printer-up-time",seconds());
    number(INT,"queued-job-count",busy());
}

static void job_attributes(void)
{
    char url[128];
    const char *uri=view.simulate?SIM_URI:URI;
    snprintf(url,sizeof(url),"%s/%u",uri,(unsigned)view.id);
    byte(2);
    str(URL,"job-uri",url);
    number(INT,"job-id",view.id);
    number(ENUM,"job-state",view.state);
    str(KEY,"job-state-reasons",view.state==9?"job-completed-successfully":view.state==3?"job-data-insufficient":
                                view.state==5?"job-printing":view.state==7?"job-canceled-by-user":"aborted-by-system");
    str(TEXT,"job-state-message",view.message);
    str(URL,"job-printer-uri",uri);
    number(INT,"time-at-creation",created);
    number(INT,"job-printer-up-time",seconds());
    str(NAME,"job-name",view.simulate?UI("Simulation", "Simulazione"):UI("AirPrint document", "Documento AirPrint"));
}

static const char *outcome(unsigned error,bool simulated)
{
    switch (error) {
    case 0: return simulated?UI("Simulation complete", "Simulazione completata"):UI("USB transfer complete", "Invio USB completato");
    case 0x0408: return UI("Print limit or microSD unavailable", "Limite di stampa o microSD non disponibile");
    case 0x0500: return UI("Out of memory", "Memoria insufficiente");
    case 0x0502: return UI("Wi-Fi disconnected", "Wi-Fi interrotto");
    case 0x0504: return UI("USB error, check printer", "Errore USB, verificare la stampante");
    case 0x0506: return UI("Printing disabled", "Stampa non abilitata");
    case 0x0508: return UI("Canceled", "Annullato");
    default: return UI("Incomplete or invalid document", "Documento incompleto o non valido");
    }
}

// Locked except while the worker is receiving, rendering and transmitting.
static unsigned operation(const request_t *q)
{
    unsigned op=u16(q->hdr+2);
    expire();
    if (op==PRINTER) { printer_attributes(); return 0; }
    if (op==JOBS) {
        if (view.id && view.simulate==session->simulate && ((view.state>=7)==q->completed)) job_attributes();
        return 0;
    }
    if (op==SEND || op==CANCEL || op==JOB) {
        if (!view.id || q->id!=view.id || session->simulate!=view.simulate) return 0x0406;
        if (op==JOB) { job_attributes(); return 0; }
        if (op==CANCEL) return cancel_locked(q->id)?0:0x0404;
        if (view.state!=3) return 0x0404;
    } else if (op!=PRINT && op!=VALIDATE && op!=CREATE) return 0x0501;
    if (q->bad_format) return 0x040a;
    if (q->bad_compression) return 0x040f;
    if (q->bad_media) return 0x040b;
    if (op==VALIDATE) return 0;
    if (op==SEND && !session->simulate && port_fault(printer_port_status())) {
        view.state=8;
        view.cancelable=false;
        view.message=port_label(printer_port_status());
        return 0x0504;
    }
    if (op!=SEND) {
        unsigned error=admission();
        if (error) {
            str(TEXT,"status-message",error==0x0507?UI("Queue busy", "Coda occupata"):
                error==0x0506 && printer_port_status()!=PORT_MISSING?UI("Printing paused", "Stampa in pausa"):port_label(printer_port_status()));
            return error;
        }
        job_mono=q->mono;
        created=seconds();
        canceled=false;
        interrupted=false;
        view=(job_view_t){.id=++seq,.state=3,.simulate=session->simulate,
            .message=UI("Waiting for document", "Attesa documento"),.cancelable=true};
    }
    if (op!=CREATE) {
        print_info_t job={.id=view.id};
        view.state=5;
        view.message=session->simulate?UI("Simulation", "Simulazione"):UI("Preparing", "Preparazione");
        display_wake();
        bool mono=job_mono || q->mono;
        pthread_mutex_unlock(&jobs);
        unsigned error=raster(&job,mono,q->calibration);
        pthread_mutex_lock(&jobs);
        if (view.cancelable && canceled) error=0x0508;
        view.cancelable=false;
        if (interrupted) error=0x0502;
        view.state=error==0x0508?7:error?8:9;
        view.message=outcome(error,session->simulate);
        if (error) { str(TEXT,"status-message",view.message); return error; }
        print_received(&job);
        job_attributes();
        // Return measurements only to the client submitting this document.
        char metrics[128];
        snprintf(metrics,sizeof(metrics),"%s %u %u %08x %u",
            job.output.bands>54*job.pages ? "color" : "mono",
            (unsigned)job.output.bands,(unsigned)job.output.bytes,
            (unsigned)job.output.crc,(unsigned)job.output.work_bytes);
        str(TEXT,"x-tinymfp-qpdl",metrics);
        snprintf(metrics,sizeof(metrics),"rx=%u render=%u jbig=%u usb=%u total=%u",
            (unsigned)job.receive_ms,(unsigned)job.render_ms,(unsigned)(job.output.jbig_us/1000),
            (unsigned)job.usb_ms,(unsigned)job.elapsed_ms);
        str(TEXT,"x-tinymfp-ms",metrics);
        str(KEY,"x-tinymfp-output",job.physical?"usb":"simulation");
        return 0;
    }
    job_attributes();
    return 0;
}

static void serve(int fd)
{
    in.fd=fd; in.start=seconds();
    request_t q={0};
    if (!headers() || !attributes(&q)) {
        static const char bad[]="HTTP/1.1 400 Bad Request\r\nConnection: close\r\nContent-Length: 0\r\n\r\n";
        send_all(fd,bad,sizeof(bad)-1);
        return;
    }
    overflow=false; used=0;
    append(q.hdr,8); byte(1);
    str(CHARSET,"attributes-charset","utf-8");
    str(LANG,"attributes-natural-language",UI("en", "it"));
    pthread_mutex_lock(&jobs);
    unsigned status=operation(&q);
    pthread_mutex_unlock(&jobs);
    byte(3);
    if (overflow) return;
    response[2]=status>>8;
    response[3]=status;
    char hdr[180];
    int n=snprintf(hdr,sizeof(hdr),"HTTP/1.1 200 OK\r\nContent-Type: application/ipp\r\n"
        "Content-Length: %u\r\nConnection: close\r\n\r\n",(unsigned)used);
    if (!send_all(fd,hdr,n) || !send_all(fd,response,used)) return;
    if (status && (in.left || (in.chunked && !in.end))) {
        // Send the IPP rejection before closing. A close with unread data
        // can reset TCP and hide the original error from a CUPS client.
        shutdown(fd,SHUT_WR);
        struct timeval timeout={.tv_usec=250000};
        setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
        uint64_t deadline=micros()+1000000;
        while (micros()<deadline && recv(fd,in.buf,sizeof(in.buf),0)>0) {}
    }
}

void ipp_serve(int fd)
{
#ifdef ESP_PLATFORM
    session=heap_caps_calloc(1,sizeof(*session),MALLOC_CAP_8BIT|MALLOC_CAP_SPIRAM);
#else
    session=calloc(1,sizeof(*session));
#endif
    if (!session) return;
    serve(fd);
    free(session);
    session=NULL;
}
