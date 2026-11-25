#ifndef WIFI_HTTP_H
#define WIFI_HTTP_H
#include <stdint.h>
#include <stddef.h>
typedef struct {
    uint8_t *body;
    size_t capacity, size;
    char header[2048], line[96], location[768];
    unsigned header_used,line_used,status,state,chunked;
    uint32_t content_length,remaining;
    int done,error;
} wifi_http;
void wifi_http_init(wifi_http *h,uint8_t *body,size_t capacity);
int wifi_http_feed(wifi_http *h,uint8_t byte);
int wifi_http_closed(wifi_http *h);
/* Returns 1 only for code=0 and a valid data.url; no credential logging. */
int wifi_metadata(const uint8_t *json,size_t size,char *url,size_t url_capacity,
                  uint32_t *cloud_version,uint32_t *file_size);
#endif
