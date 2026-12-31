// Fixed 480 x 800 dashboard shared by the device and the LVGL desktop test.
#include "ui_language.h"
#include "panel_ui.h"
#include "lvgl.h"
#include "device_status.h"
#include <stdio.h>
#include <string.h>

enum { NAVY=0x102e40, TEAL=0x006f66, GRAY=0x364f60, WHITE=0xffffff, AMBER=0x915500,
       PALE=0xeaf1f3, MINT=0x9fe5d6, RED=0xa33129, TONER_WIDTH=88 };
static const unsigned ink[]={NAVY,0x009bca,0xd54780,0xe9b600};
#define F(n) (&lv_font_montserrat_##n)
static lv_obj_t *home,*tech,*session,*policy,*printer,*port,*stage,*title,*line2,
    *bar,*net,*ip,*code,*tip,*footer,*detail[12],*fingerprint[4],*accent,*button,*action,*hint,*progress;
static lv_obj_t *toners,*note,*amount[4],*fill[4];

static lv_obj_t *box(lv_obj_t *parent,int x,int y,int w,int h,unsigned color,int radius)
{
    lv_obj_t *o=lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o,w,h);
    lv_obj_set_pos(o,x,y);
    lv_obj_set_style_bg_color(o,lv_color_hex(color),0);
    lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
    lv_obj_set_style_radius(o,radius,0);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent,int x,int y,int w,const lv_font_t *font,unsigned color,const char *s)
{
    lv_obj_t *o=lv_label_create(parent);
    lv_obj_set_style_text_font(o,font,0);
    lv_obj_set_style_text_color(o,lv_color_hex(color),0);
    lv_obj_set_pos(o,x,y);
    lv_obj_set_width(o,w);
    lv_label_set_long_mode(o,LV_LABEL_LONG_CLIP);
    lv_label_set_text(o,s);
    return o;
}

static void visible(lv_obj_t *o,bool show)
{
    if (show) lv_obj_remove_flag(o,LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(o,LV_OBJ_FLAG_HIDDEN);
}

static void render_printer(const panel_view_t *p)
{
    bool connected=p->usb_ok && p->present;
    bool samsung=connected && p->samsung_label && p->samsung_label[0];
    bool check=samsung && !p->samsung_verified;
    bool show=p->toner_valid && connected;
    for (int i=0;i<4;i++) if (p->toner[i]>100) show=false;
    unsigned level=samsung?p->samsung_level:
        (!connected || port_fault(p->port)?2:port_wake_candidate(p->port)?1:0);
    if (check && !level) level=1;
    unsigned color=level>=2?RED:level?AMBER:GRAY;
    lv_obj_set_style_bg_color(accent,lv_color_hex(level>=2?RED:level?0xc68725:TEAL),0);
    if (samsung && p->samsung_code && p->samsung_code[0])
        lv_label_set_text_fmt(printer,"Samsung   /   %s",p->samsung_code);
    else lv_label_set_text(printer,!p->usb_ok?UI("USB error", "Errore USB"):p->present?UI("Samsung connected", "Samsung collegata"):UI("Samsung disconnected", "Samsung scollegata"));
    const char *status=!p->usb_ok?UI("Check hub and USB cable", "Verifica hub e cavo USB"):!p->present?UI("Check power and USB cable", "Verifica alimentazione e cavo USB"):
                       samsung?p->samsung_label:port_label(p->port);
    lv_obj_set_style_text_color(port,lv_color_hex(samsung?color:GRAY),0);
    lv_label_set_text(port,status);
    lv_obj_set_y(accent,show?16:25);
    lv_obj_set_y(printer,show?7:16);
    lv_obj_set_y(port,show?39:65);
    lv_obj_set_y(note,show?13:22);
    lv_obj_set_style_text_color(note,lv_color_hex(check?color:GRAY),0);
    lv_label_set_text(note,check?UI("Unverified", "Da verificare"):UI("Toner estimate", "Stima toner"));
    visible(note,show || check);
    visible(toners,show);
    if (!show) return;
    for (int i=0;i<4;i++) {
        unsigned value=p->toner[i];
        lv_label_set_text_fmt(amount[i],"%c %u%%","KCMY"[i],value);
        visible(fill[i],value!=0);
        if (value) lv_obj_set_width(fill[i],(TONER_WIDTH*value+50)/100);
    }
}

panel_action_t panel_button(const panel_view_t *p)
{
    if (!p->touch || p->diagnostics || p->toner_busy || p->access_key[0] || !p->code[0] ||
        !p->usb_ok || !p->present || p->wake[0] || p->job.state==3 || p->job.state==5)
        return PANEL_NONE;
    if (p->mode==PAPER_AUTO) return PANEL_PAUSE;
    if (p->mode==PAPER_PAUSED && !port_fault(p->port)) return PANEL_ENABLE;
    return PANEL_NONE;
}

void panel_progress(unsigned percent)
{
    visible(progress,percent!=0);
    if (percent) lv_obj_set_width(progress,400*percent/100);
}

void panel_create(void)
{
    lv_obj_t *screen=lv_screen_active();
    lv_obj_set_style_bg_color(screen,lv_color_hex(PALE),0);
    lv_obj_remove_flag(screen,LV_OBJ_FLAG_SCROLLABLE);
    label(screen,24,24,360,F(20),NAVY,"TINYMFP   /   CLP-365");
    for (int i=0;i<4;i++) box(screen,379+i*20,24,14,24,ink[(i+1)%4],4);

    home=box(screen,0,66,480,660,PALE,0);
    lv_obj_t *banner=box(home,18,0,444,148,NAVY,18);
    label(banner,22,18,400,F(20),MINT,UI("CURRENT SESSION", "SESSIONE ATTUALE"));
    session=label(banner,22,46,403,F(32),WHITE,UI("Starting up", "Avvio in corso"));
    policy=label(banner,22,102,404,F(20),WHITE,"");

    lv_obj_t *state=box(home,18,162,444,114,WHITE,16);
    accent=box(state,20,25,12,12,TEAL,6);
    printer=label(state,44,16,382,F(24),NAVY,"Samsung CLP-365");
    port=label(state,22,65,404,F(20),GRAY,"");
    note=label(state,290,13,132,F(16),GRAY,"");
    lv_obj_set_style_text_align(note,LV_TEXT_ALIGN_RIGHT,0);
    toners=box(state,22,67,400,40,WHITE,0);
    for (int i=0;i<4;i++) {
        amount[i]=label(toners,104*i,0,TONER_WIDTH,F(20),NAVY,"");
        lv_obj_t *track=box(toners,104*i,28,TONER_WIDTH,7,PALE,3);
        fill[i]=box(track,0,0,TONER_WIDTH,7,ink[i],3);
    }
    visible(note,false);
    visible(toners,false);

    button=box(home,BUTTON_X,BUTTON_Y-66,BUTTON_W,BUTTON_H,TEAL,16);
    action=label(button,12,10,420,F(24),WHITE,"");
    hint=label(button,12,44,420,F(20),WHITE,"");
    lv_obj_set_style_text_align(action,LV_TEXT_ALIGN_CENTER,0);
    lv_obj_set_style_text_align(hint,LV_TEXT_ALIGN_CENTER,0);
    progress=box(button,22,76,400,6,MINT,3);
    visible(progress,false);
    visible(button,false);

    lv_obj_t *work=box(home,18,392,444,130,WHITE,16);
    title=label(work,22,10,402,F(20),TEAL,UI("PRINT QUEUE", "CODA DI STAMPA"));
    stage=label(work,22,39,403,F(24),NAVY,UI("Waiting", "In attesa"));
    line2=label(work,22,76,402,F(20),GRAY,"");
    bar=lv_bar_create(work);
    lv_obj_set_size(bar,400,10);
    lv_obj_set_pos(bar,22,109);
    lv_obj_set_style_bg_color(bar,lv_color_hex(PALE),LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar,LV_OPA_COVER,LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar,lv_color_hex(TEAL),LV_PART_INDICATOR);
    visible(bar,false);

    lv_obj_t *access=box(home,18,534,444,126,WHITE,16);
    net=label(access,22,8,403,F(20),TEAL,"Wi-Fi");
    ip=label(access,22,36,403,F(24),NAVY,"");
    code=label(access,22,68,402,F(24),NAVY,"");
    tip=label(access,22,99,402,F(20),GRAY,"");

    tech=box(screen,18,66,444,654,WHITE,16);
    label(tech,22,22,402,F(32),NAVY,UI("Diagnostics", "Diagnostica"));
    for (int i=0;i<12;i++)
        detail[i]=label(tech,22,65+38*i,402,F(24),i==0 || i==5 || i==9?TEAL:GRAY,"");
    label(tech,22,523,402,F(16),TEAL,"HTTPS   /   SHA-256");
    for (int i=0;i<4;i++) fingerprint[i]=label(tech,22,548+24*i,402,F(20),NAVY,"");
    visible(tech,false);
    footer=label(screen,24,750,434,F(20),TEAL,"");
}

void panel_render(const panel_view_t *p)
{
    const job_view_t j=p->job;
    bool busy=j.state==5 || j.state==3;
    bool setup=p->access_key[0]!=0;
    bool diag=p->diagnostics && !busy;
    panel_action_t target=panel_button(p);
    visible(home,!diag);
    visible(tech,diag);
    if (diag) {
        for (int i=0;i<4;i++) {
            if (p->fingerprint && strlen(p->fingerprint)==64) {
                const char *row=p->fingerprint+i*16;
                lv_label_set_text_fmt(fingerprint[i],"%.4s   %.4s   %.4s   %.4s",row,row+4,row+8,row+12);
            } else lv_label_set_text(fingerprint[i],"");
        }
        lv_label_set_text_fmt(detail[0],"USB HS  /  Hub VIA %s",p->via?UI("present", "presente"):UI("absent", "assente"));
        for (int i=0;i<4;i++) lv_label_set_text(detail[i+1],p->devices[i]);
        if (!p->devices[3][0]) lv_label_set_text(detail[4],p->hardware);
        if (!p->devices[2][0]) lv_label_set_text(detail[3],p->network);
        lv_label_set_text_fmt(detail[5],UI("USB   /   Claims %u   Sends %u", "USB   /   Aperture %u   Invii %u"),p->claims,p->sends);
        if (p->port>=0) lv_label_set_text_fmt(detail[6],"0x%02X   %s",(unsigned)p->port,p->port==PORT_AMBIGUOUS?UI("Check printer lights", "Controlla le spie"):port_label(p->port));
        else lv_label_set_text(detail[6],port_label(p->port));
        lv_label_set_text_fmt(detail[7],UI("SD   /   Jobs %u   /   %u KiB", "SD   /   Lavori %u   /   %u KiB"),p->sd_jobs,(p->sd_bytes+1023)/1024);
        lv_label_set_text_fmt(detail[8],UI("PSRAM   %u MiB free of 32", "PSRAM   %u MiB liberi su 32"),p->free_mb);
        lv_label_set_text_fmt(detail[9],"ESP32-P4    /    %s",p->firmware);
        lv_label_set_text_fmt(detail[10],"Display %u%%    /    Touch %s",p->brightness,p->touch?UI("active", "attivo"):UI("absent", "assente"));
        lv_label_set_text_fmt(detail[11],UI("Uptime %u h %02u min", "Acceso da %u h %02u min"),p->seconds/3600,(p->seconds/60)%60);
    } else {
        const char *mode=setup?UI("Set up Wi-Fi", "Configura Wi-Fi"):p->mode==PAPER_AUTO?UI("Automatic printing", "Stampa automatica"):
            p->mode==PAPER_ONCE?UI("One job", "Una stampa"):p->mode==PAPER_SAMPLE?UI("Mac test", "Prova Mac"):UI("Printing paused", "Stampa in pausa");
        lv_label_set_text(session,mode);
        bool enable=target==PANEL_ENABLE;
        visible(button,true);
        lv_obj_set_style_bg_color(button,lv_color_hex(enable?TEAL:target==PANEL_PAUSE?NAVY:PALE),0);
        lv_obj_set_style_text_color(action,lv_color_hex(target?WHITE:GRAY),0);
        lv_obj_set_style_text_color(hint,lv_color_hex(target?WHITE:GRAY),0);
        lv_label_set_text(action,enable?UI("Enable printing", "Attiva stampa"):target==PANEL_PAUSE?UI("Pause printing", "Sospendi stampa"):
                          busy?UI("Job in progress", "Lavoro in corso"):setup?UI("Wi-Fi setup", "Configurazione Wi-Fi"):
                          p->toner_busy?UI("Reading toner", "Lettura toner"):p->wake[0]?UI("Waking Samsung", "Risveglio Samsung"):UI("Unavailable", "Comando non disponibile"));
        lv_label_set_text(hint,target?UI("Hold for 2 seconds", "Tieni premuto per 2 secondi"):
                          busy?UI("Wait for the job to finish", "Attendi la fine del lavoro"):setup?UI("Open the page shown below", "Apri la pagina indicata sotto"):
                          p->toner_busy?UI("Waiting for response", "Attendi la risposta"):!p->present?UI("Connect the Samsung", "Collega la Samsung"):!p->touch?UI("Use the web dashboard", "Usa la pagina web"):
                          !p->code[0]?UI("Waiting for connection", "Attendi la connessione"):UI("Check printer status", "Controlla lo stato della stampante"));
        lv_label_set_text(policy,p->automatic?UI("Next power-up  /  Automatic", "Prossima accensione  /  Automatica"):UI("Next power-up  /  Paused", "Prossima accensione  /  In pausa"));
        render_printer(p);
        if (j.id) lv_label_set_text_fmt(title,"%s   /   %u",j.simulate?UI("SIMULATION", "SIMULAZIONE"):UI("JOB", "LAVORO"),(unsigned)j.id);
        else lv_label_set_text(title,UI("PRINT QUEUE", "CODA DI STAMPA"));
        const char *phase=p->wake[0]?p->wake:j.id?j.message:UI("No jobs", "Nessun lavoro");
        if (!p->wake[0] && j.id && j.state==9 && !j.simulate && p->engine && *p->engine)
            phase=p->engine;
        if (!strcmp(phase,UI("Print limit or microSD unavailable", "Limite di stampa o microSD non disponibile"))) phase=UI("Check memory and microSD", "Verifica memoria e microSD");
        lv_obj_set_style_text_font(stage,strlen(phase)>27?F(20):F(24),0);
        lv_label_set_text(stage,phase);
        lv_obj_set_style_text_color(stage,lv_color_hex(j.state==8?RED:NAVY),0);
        if (busy && j.page) {
            if (j.total) lv_label_set_text_fmt(line2,UI("Page %u of %u    /    %u%%", "Pagina %u di %u    /    %u%%"),(unsigned)j.page,(unsigned)j.total,(unsigned)j.percent);
            else lv_label_set_text_fmt(line2,UI("Page %u    /    %u%%", "Pagina %u    /    %u%%"),(unsigned)j.page,(unsigned)j.percent);
        } else lv_label_set_text(line2,busy?UI("Receiving document", "Ricezione dal dispositivo"):j.state==9?p->summary:
                        j.state==8?UI("Check queue before retrying", "Verifica la coda prima di riprovare"):j.state==7?UI("Document canceled", "Documento annullato"):
                        p->mode==PAPER_AUTO?UI("Open to network devices", "Coda aperta ai dispositivi di rete"):target==PANEL_ENABLE?UI("Check queues before enabling", "Controlla le code prima di attivare"):UI("Manage printing on the web", "Gestisci la stampa via web"));
        visible(bar,j.state==5);
        if (j.state==5) lv_bar_set_value(bar,j.percent,LV_ANIM_OFF);
        lv_label_set_text(net,p->network);
        lv_label_set_text(ip,p->url);
        lv_label_set_text(code,p->code);
        lv_label_set_text(tip,setup?p->access_key:!p->touch?UI("Use the web dashboard", "Usa la pagina web"):p->mode==PAPER_PAUSED?
                          UI("Double tap here to wake printer", "Doppio tocco qui per il risveglio"):UI("Tap here for USB status", "Tocca qui per lo stato USB"));
    }
    lv_label_set_text(footer,!p->touch?UI("Display on   /   Web controls", "Display attivo   /   Gestione via web"):diag?
                      UI("Hold 1 s to return home", "Premi 1 s per tornare alla home"):busy?UI("Converting and sending document", "Conversione e invio del documento"):
                      setup?UI("Join the network shown above", "Collegati alla rete indicata sopra"):UI("Diagnostics   /   Hold here for 1 s", "Diagnostica   /   Premi qui per 1 s"));
}
