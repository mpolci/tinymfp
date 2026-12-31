#include <stdio.h>
#include "usb_print.h"
#include "ipp.h"
#include "device_status.h"
#include "wake.h"
#include <stdatomic.h>
#include "network.h"
#include "preferences.h"
#include "gesture.h"
#include "panel_ui.h"
#include "toner.h"
#include "engine.h"
#include "spill.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "display.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_heap_caps.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_ldo_regulator.h"
#include "esp_psram.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

enum { WIDTH = 480, HEIGHT = 800, BACKLIGHT = 23, RESET = 5 };
enum { BACKLIGHT_PERCENT = 40 };
static esp_lcd_panel_handle_t panel;
static atomic_bool diagnostics;
static uint32_t switched;
bool display_diagnostics(void) { return diagnostics; }
static atomic_uint brightness=BACKLIGHT_PERCENT;
static uint32_t activity;
static bool keep_on=true;
static void start_backlight(void)
{
    // Match Guition's 5 kHz, 10-bit PWM. Enable only after the first frame.
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .timer_num = LEDC_TIMER_1,
        .duty_resolution = LEDC_TIMER_10_BIT, .freq_hz = 5000,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    const ledc_channel_config_t channel = {
        .gpio_num = BACKLIGHT, .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_1, .timer_sel = LEDC_TIMER_1,
        .duty = 1023 * BACKLIGHT_PERCENT / 100,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

static void start_panel(void)
{
    ESP_ERROR_CHECK(gpio_set_direction(BACKLIGHT, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(BACKLIGHT, 0));
    esp_ldo_channel_handle_t power;
    const esp_ldo_channel_config_t ldo = {.chan_id = 3, .voltage_mv = 2500};
    ESP_ERROR_CHECK(esp_ldo_acquire_channel(&ldo, &power));

    esp_lcd_dsi_bus_handle_t bus;
    // Automatic PHY reference clock selection is required for P4 rev 3.x.
    const esp_lcd_dsi_bus_config_t dsi = {.num_data_lanes = 2, .lane_bit_rate_mbps = 750};
    ESP_ERROR_CHECK(esp_lcd_new_dsi_bus(&dsi, &bus));
    esp_lcd_panel_io_handle_t io;
    const esp_lcd_dbi_io_config_t dbi = {.lcd_cmd_bits = 8, .lcd_param_bits = 8};
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_dbi(bus, &dbi, &io));
    const esp_lcd_dpi_panel_config_t dpi = {
        .dpi_clock_freq_mhz = 28, .in_color_format = LCD_COLOR_FMT_RGB565,
        .out_color_format = LCD_COLOR_FMT_RGB565, .num_fbs = 1,
        .video_timing = {
            .h_size = WIDTH, .v_size = HEIGHT,
            .hsync_back_porch = 42, .hsync_pulse_width = 12, .hsync_front_porch = 42,
            .vsync_back_porch = 8, .vsync_pulse_width = 2, .vsync_front_porch = 166,
        },
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_dpi(bus, &dpi, &panel));
    ESP_ERROR_CHECK(gpio_set_direction(RESET, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(RESET, 0));
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_ERROR_CHECK(gpio_set_level(RESET, 1));
    vTaskDelay(pdMS_TO_TICKS(120));
    static const struct {
        uint8_t cmd, bytes[16], len, delay_ms;
    } seq[] = {
        {0xff, {0x77, 1, 0, 0, 0}, 5, 0},
        {0x36, {0}, 1, 0}, {0x3a, {0x55}, 1, 0},
#include "panel_commands.inc"
    };
    for (size_t i = 0; i < sizeof(seq)/sizeof(seq[0]); ++i) {
        ESP_ERROR_CHECK(esp_lcd_panel_io_tx_param(io, seq[i].cmd, seq[i].bytes, seq[i].len));
        if (seq[i].delay_ms) vTaskDelay(pdMS_TO_TICKS(seq[i].delay_ms));
    }
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
}

static uint32_t millis(void) { return esp_timer_get_time() / 1000; }

unsigned display_brightness(void) { return brightness; }

static hold_t hold;
static panel_action_t button;
static uint32_t displayed_job;

bool display_tick(void)
{
    uint32_t now=millis();
    bool refresh=false;
    if (display_wake_pending() || keep_on) activity=now;
    static uint32_t previous;
    static bool first_tap;
    contact_t p;
    unsigned before=hold.progress;
    if (touch_poll(&p)) {
        bool fresh=!hold.down && p.fingers==1;
        if (p.fingers) activity=now;
        if (fresh && !on_button(p) && brightness && p.x<480 && p.y<800) {
            bool twice=first_tap && now-previous>=140 && now-previous<=800;
            first_tap=!twice;
            previous=now;
            if (!twice || !wake_request()) {
                request_port_status();
                toner_refresh();
            }
        } else if (fresh || p.fingers>1) first_tap=false;
        panel_action_t action=gesture(&hold,p,now,button,displayed_job,brightness==0);
        if (action==PANEL_DIAG) {
            diagnostics=!diagnostics;
            switched=activity=now;
            refresh=true;
        } else if (action==PANEL_ENABLE || action==PANEL_PAUSE) {
            if (network_online() && !wake_active())
                job_panel_mode(action==PANEL_ENABLE,displayed_job);
            refresh=true;
        }
    }
    if (hold.down && now-hold.last>300) cancel_hold(&hold);
    if (before!=hold.progress) {
        panel_progress(hold.progress);
        lv_refr_now(NULL);
    }
    if (diagnostics && (now-switched>=30000 || !touch_online())) diagnostics=false;
    uint32_t idle=now-activity;
    // Keep the access code readable until the first successful touch.
    unsigned level=idle_level(preferences_read(),idle,touch_online() && touch_count());
    if (brightness==level) return refresh;
    if (ledc_set_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_1,1023*level/100)==ESP_OK &&
        ledc_update_duty(LEDC_LOW_SPEED_MODE,LEDC_CHANNEL_1)==ESP_OK) brightness=level;
    return refresh;
}

static void flush(lv_display_t *disp, const lv_area_t *area, uint8_t *pixels)
{
    // With no draw accelerator the DPI driver copies the rectangle synchronously.
    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel, area->x1, area->y1,
                                             area->x2 + 1, area->y2 + 1, pixels));
    lv_display_flush_ready(disp);
}

void display_init(void)
{
    start_panel();
    lv_init();
    lv_tick_set_cb(millis);
    lv_display_t *disp = lv_display_create(WIDTH, HEIGHT);
    size_t size = WIDTH * 32 * sizeof(uint16_t);
    void *buf = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(buf ? ESP_OK : ESP_ERR_NO_MEM);
    lv_display_set_buffers(disp, buf, NULL, size, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(disp, flush);
    panel_create();
    lv_refr_now(disp);
    start_backlight();
}

void display_update(const usb_snapshot_t *s, unsigned seconds)
{
    net_view_t net;
    network_tick(s,&net);
    char summary[96],version[64],hardware[64];
    printer_summary(summary,sizeof(summary),false);
    snprintf(version,sizeof(version),"v%s / %s",esp_app_get_description()->version,
             esp_ota_get_running_partition()->label);
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    uint32_t flash=0;
    esp_flash_get_size(NULL,&flash);
    snprintf(hardware,sizeof(hardware),"Rev. %u.%u    /    Flash %u MiB",
             chip.revision/100,chip.revision%100,(unsigned)(flash>>20));
    job_view_t j=job_view();
    paper_mode_t mode_now=output_mode();
    if (j.state==3 || j.state==5) diagnostics=false;
    keep_on=mode_now==PAPER_SAMPLE || mode_now==PAPER_ONCE || net.key[0] ||
            !net.code[0] || j.state==5 || j.state==3 || diagnostics;
    panel_view_t v={
        .network=net.mode,.url=net.addr,.access_key=net.key,.code=net.code,
        .summary=summary,.wake=wake_active()?wake_message():"",.firmware=version,.hardware=hardware,.fingerprint=net.fingerprint,
        .job=j,.mode=mode_now,.port=printer_port_status(),.usb_ok=s->error==ESP_OK,
        .present=s->printer,.via=s->via,.automatic=preferences_read().automatic,.touch=touch_online(),
        .diagnostics=diagnostics,.seconds=seconds,.free_mb=heap_caps_get_free_size(MALLOC_CAP_SPIRAM)>>20,
        .sd_jobs=spill_verified_jobs(),.sd_bytes=spill_verified_bytes(),.claims=printer_claims(),
        .sends=printer_sends(),.brightness=display_brightness()
    };
    toner_view_t ink=toner_view();
    engine_view_t engine=engine_view();
    if (j.id==engine.job && !j.simulate && j.state==9) v.engine=engine.phase;
    if (ink.samsung && (!port_fault(v.port) || ink.samsung->level>=2)) {
        v.samsung_label=samsung_label(ink.samsung);
        v.samsung_code=ink.samsung->code;
        v.samsung_verified=ink.samsung->verified;
        v.samsung_level=ink.samsung->level;
    }
    v.toner_valid=ink.valid;
    v.toner_busy=ink.busy;
    for (unsigned i=0;i<4;i++) {
        v.devices[i]=s->devices[i];
        v.toner[i]=ink.raw[i+4];
    }
    button=panel_button(&v);
    displayed_job=j.id;
    panel_render(&v);
    lv_refr_now(NULL);
}
