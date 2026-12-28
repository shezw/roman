#include "driver/uart.h"
#include "esp_attr.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_psram.h"
#include "esp_rom_crc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "soc/rtc_cntl_reg.h"
#include "aster/aster.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>

_Static_assert(sizeof(int)==sizeof(int32_t) && _Alignof(int)==_Alignof(int32_t),"Xtensa tile ABI");
static uint64_t clock_ns(void *ctx){(void)ctx;return (uint64_t)esp_timer_get_time()*1000;}
/* Aster requires these hooks. A filesystem read would invalidate this workload. */
static AsterStatus no_open(void *c,const char *p,void **f,uint64_t *n){abort();}
static AsterStatus no_read(void *c,void *f,uint64_t o,void *b,size_t n,size_t *r){abort();}
static void no_close(void *c,void *f){abort();}
AsterPlatform aster_posix_platform(void){
    return (AsterPlatform){.now_ns=clock_ns,.file_open=no_open,.file_read_at=no_read,.file_close=no_close};
}
static int round_no;
static void report(const char *name,const char *suffix,double us,size_t peak_bytes,double calls,
                   const void *pixels,size_t bytes){
    uint32_t crc=esp_rom_crc32_le(0,pixels,bytes);
    printf("RESULT,%d,%s%s,%.6f,%zu,%.3f,%zu,%08" PRIx32 "\n",
           round_no,name,suffix,us,peak_bytes,calls,bytes,crc);
    fflush(stdout);
    if(round_no==0){
        /* Binary frames follow the CSV header at full speed on a separate, untimed pass. */
        if(uart_write_bytes(UART_NUM_0,pixels,bytes)!=(int)bytes)abort();
        uart_wait_tx_done(UART_NUM_0,portMAX_DELAY);
    }
    vTaskDelay(1);
}
#include "../../aster.c"

void app_main(void){
    const int port=UART_NUM_0;
    ESP_ERROR_CHECK(uart_driver_install(port,1024,0,0,NULL,0));
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    const char *label=BACKEND==ASTER_ROMAN?"roman":"cairo";
    printf("READY,%s,esp32s3,rev%d,%dMHz,psram=%zu\n",label,chip.revision,
           CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,esp_psram_get_size());
    char line[48];size_t n=0;
    for(;;){
        uint8_t c;
        if(uart_read_bytes(port,&c,1,pdMS_TO_TICKS(200))<=0)continue;
        if(c!='\r' && c!='\n'){if(n+1<sizeof line)line[n++]=c;continue;}
        line[n]=0;n=0;
        if(!strcmp(line,"download")){
            REG_WRITE(RTC_CNTL_OPTION1_REG, RTC_CNTL_FORCE_DOWNLOAD_BOOT);
            esp_restart();
        }
        if(!strcmp(line,"status")){
            printf("STATUS,%s,esp32s3,rev%d,%dMHz,psram=%zu\n",label,chip.revision,
                   CONFIG_ESP_DEFAULT_CPU_FREQ_MHZ,esp_psram_get_size());
        }
        int rounds=0,cycles=0;
        if(sscanf(line,"bench %d %d",&rounds,&cycles)!=2 || rounds<0 || rounds>31 || cycles<1 || cycles>128)continue;
        if(!rounds){
            fflush(stdout);
            uart_wait_tx_done(port,portMAX_DELAY);
            ESP_ERROR_CHECK(uart_set_baudrate(port,921600));
            vTaskDelay(pdMS_TO_TICKS(500));
        }
        for(round_no=rounds?1:0;round_no<=rounds;round_no++)benchmark(cycles);
        /* ESP-IDF reports unused bytes. Record before the optional serial frame pass. */
        printf("STACK,%u,%u\n", (unsigned)CONFIG_ESP_MAIN_TASK_STACK_SIZE,
               (unsigned)uxTaskGetStackHighWaterMark(NULL));
        printf("DONE,%s,%d,%d\n",label,rounds,cycles);
        fflush(stdout);
        uart_wait_tx_done(port,portMAX_DELAY);
        ESP_ERROR_CHECK(uart_set_baudrate(port,115200));
    }
}
