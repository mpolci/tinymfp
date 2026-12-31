// The Wi-Fi coprocessor owns SDMMC slot 1 and the shared controller.
// Never initialize/deinitialize that controller here. Only card_drive mounts FAT.
#include "card_probe.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "driver/sdmmc_host.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"
#include "esp_heap_caps.h"
#include "diskio_impl.h"
#include "diskio_sdmmc.h"

#if CONFIG_ESP_HOSTED_SDIO_SLOT != 1
#error "Verify Guition SDIO slots before enabling the card probe"
#endif

static sdmmc_card_t card;
static sd_pwr_ctrl_handle_t power;
static bool slot_open,initialized;

static esp_err_t start_slot(void)
{
    if (initialized) return ESP_OK;
    if (!power) {
        sd_pwr_ctrl_ldo_config_t cfg={.ldo_chan_id=4};
        esp_err_t err=sd_pwr_ctrl_new_on_chip_ldo(&cfg,&power);
        if (err!=ESP_OK) return err;
    }
    if (!slot_open) {
        sdmmc_slot_config_t slot=SDMMC_SLOT_CONFIG_DEFAULT();
        slot.width=4;
        esp_err_t err=sdmmc_host_init_slot(SDMMC_HOST_SLOT_0,&slot);
        if (err!=ESP_OK) return err;
        slot_open=true;
    }
    sdmmc_host_t host=SDMMC_HOST_DEFAULT();
    host.slot=SDMMC_HOST_SLOT_0;
    host.max_freq_khz=SDMMC_FREQ_DEFAULT;
    host.pwr_ctrl_handle=power;
    esp_err_t err=sdmmc_card_init(&host,&card);
    initialized=err==ESP_OK;
    return err;
}

// Mounted lazily only for an oversized document. A failed mount never
// triggers a format or changes the SDIO slot used by the Wi-Fi link.
int card_drive(void)
{
    static FATFS fs;
    static BYTE drive=FF_DRV_NOT_USED;
    if (drive!=FF_DRV_NOT_USED) return drive;
    if (start_slot()!=ESP_OK || !card.is_mem || card.csd.sector_size!=512) return -1;
    BYTE d;
    if (ff_diskio_get_drive(&d)!=ESP_OK || d>9) return -1;
    ff_diskio_register_sdmmc(d,&card);
    char path[3]={(char)('0'+d),':',0};
    if (f_mount(&fs,path,1)!=FR_OK) {
        f_mount(NULL,path,0);
        ff_diskio_unregister(d);
        return -1;
    }
    drive=d;
    return drive;
}

static const char *signature(const uint8_t *b)
{
    if (b[510]!=0x55 || b[511]!=0xaa) return "unknown";
    if (!memcmp(b+3,"EXFAT   ",8)) return "exFAT";
    if (!memcmp(b+82,"FAT32   ",8)) return "FAT32";
    if (!memcmp(b+54,"FAT16   ",8)) return "FAT16";
    if (!memcmp(b+54,"FAT12   ",8)) return "FAT12";
    return "unknown";
}

int card_probe(char *out,size_t cap)
{
    esp_err_t err=start_slot();
    const char *stage="init", *fs="unknown";
    unsigned mib=0,reads=0;
    if (err==ESP_OK) {
        stage="geometry";
        if (!card.is_mem || card.csd.sector_size!=512 || card.csd.capacity<=0)
            err=ESP_ERR_NOT_SUPPORTED;
        else mib=(unsigned)card.csd.capacity/2048u;
    }
    if (err==ESP_OK) {
        stage="read";
        uint8_t *b=heap_caps_aligned_alloc(64,512,MALLOC_CAP_DMA|MALLOC_CAP_INTERNAL);
        if (!b) err=ESP_ERR_NO_MEM;
        else {
            err=sdmmc_read_sectors(&card,b,0,1);
            if (err==ESP_OK) {
                ++reads;
                fs=signature(b);
                // Recognize a primary FAT partition only. Do not follow
                // extended tables, arbitrary file paths or card contents.
                const uint8_t *p=b+446;
                uint32_t lba=p[8]|(p[9]<<8)|(p[10]<<16)|((uint32_t)p[11]<<24);
                unsigned type=p[4];
                if (!strcmp(fs,"unknown") && b[510]==0x55 && b[511]==0xaa &&
                    (type==1 || type==4 || type==6 || type==7 || type==11 || type==12 || type==14) &&
                    lba>0 && lba<(uint32_t)card.csd.capacity) {
                    err=sdmmc_read_sectors(&card,b,lba,1);
                    if (err==ESP_OK) { ++reads; fs=signature(b); }
                }
            }
            explicit_bzero(b,512);
            free(b);
        }
    }
    if (err==ESP_OK) stage="done";
    return snprintf(out,cap,"{\"stage\":\"%s\",\"result\":\"%s\",\"capacity_mib\":%u,"
        "\"sectors_read\":%u,\"signature\":\"%s\"}",stage,esp_err_to_name(err),mib,reads,fs);
}
