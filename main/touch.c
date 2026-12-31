// Guition JC4880P443C. Read a GT911 without resetting the shared panel.
#include "display.h"
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include <stdatomic.h>
#include <string.h>

static i2c_master_bus_handle_t bus;
static i2c_master_dev_handle_t touch;
static atomic_bool online, wake;
static atomic_uint touches;
static unsigned failures;
static bool down;
bool display_wake_pending(void) { return atomic_exchange(&wake,false); }

static bool read_reg(uint16_t reg,uint8_t *dst,size_t n)
{
    uint8_t bytes[]={reg>>8,reg};
    return i2c_master_transmit_receive(touch,bytes,sizeof(bytes),dst,n,20)==ESP_OK;
}

void touch_start(void)
{
    i2c_master_bus_config_t cfg={.i2c_port=I2C_NUM_0,.sda_io_num=7,.scl_io_num=8,
        .clk_source=I2C_CLK_SRC_DEFAULT,.glitch_ignore_cnt=7,.flags.enable_internal_pullup=true};
    if (i2c_new_master_bus(&cfg,&bus)!=ESP_OK) return;
    const uint8_t candidates[]={0x5d,0x14};
    for (unsigned i=0;i<sizeof(candidates);i++) {
        if (i2c_master_probe(bus,candidates[i],30)!=ESP_OK) continue;
        i2c_device_config_t dev={.dev_addr_length=I2C_ADDR_BIT_LEN_7,
            .device_address=candidates[i],.scl_speed_hz=100000};
        if (i2c_master_bus_add_device(bus,&dev,&touch)!=ESP_OK) continue;
        uint8_t id[4];
        if (read_reg(0x8140,id,4) && !memcmp(id,"911",3)) {
            online=true;
            return;
        }
        i2c_master_bus_rm_device(touch);
        touch=NULL;
    }
}

bool touch_online(void) { return online; }
unsigned touch_count(void) { return touches; }
void display_wake(void) { wake=true; }

// Read the first point before acknowledging the GT911 ready flag.
// Multi-touch and I2C faults invalidate a hold until a clean release.
bool touch_poll(contact_t *p)
{
    static int64_t next;
    int64_t t=esp_timer_get_time();
    if (!online || t<next) return false;
    next=t+60000;
    uint8_t data[6];
    const uint8_t clear[]={0x81,0x4e,0};
    if (!read_reg(0x814e,data,sizeof(data)) || ((data[0]&128) &&
        i2c_master_transmit(touch,clear,sizeof(clear),20)!=ESP_OK)) {
        if (++failures>=5) online=false;
        *p=(contact_t){.fingers=255};
        return true;
    }
    failures=0;
    if (!(data[0]&128)) return false;
    *p=(contact_t){.fingers=data[0]&15,.x=data[2]+256u*data[3],.y=data[4]+256u*data[5]};
    if (p->fingers==1 && !down) ++touches;
    down=p->fingers!=0;
    return true;
}
