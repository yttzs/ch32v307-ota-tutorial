#ifndef ESP_WIFI_H
#define ESP_WIFI_H
#include "ota.h"
typedef struct {
    const char *ssid,*password,*uid,*topic;
    unsigned device_type,https_download;
} wifi_settings;
/* HAL: UART2 DMA, monotonic timer, redacted UART1 stage logs. */
int wifi_io_open(uint32_t baud);
int wifi_io_read(unsigned timeout_ms);
int wifi_io_send(const uint8_t *data,unsigned length);
uint32_t wifi_io_millis(void);
void wifi_io_sleep(unsigned ms);
void wifi_io_stop(void);
void wifi_log(const char *text);
unsigned esp_probe(void);
int esp_fetch_package(const wifi_settings *settings,uint8_t *buffer,unsigned capacity,unsigned *size);
/* Validate package in RAM first; only then erase/program the STAGING area. */
int wifi_stage_package(const uint8_t *package,unsigned size);
#endif
