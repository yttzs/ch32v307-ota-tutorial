#include "esp_wifi.h"
#include "wifi_http.h"
#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif
typedef int (*open_fn)(uint32_t);
typedef int (*read_fn)(unsigned);
typedef int (*send_fn)(const uint8_t *,unsigned);
typedef uint32_t (*clock_fn)(void);
typedef void (*sleep_fn)(unsigned);
typedef void (*log_fn)(const char *);
static open_fn f_open;static read_fn f_read;static send_fn f_send;
static clock_fn f_clock;static sleep_fn f_sleep;static log_fn f_log;
EXPORT void wifi_test_bind(open_fn a,read_fn b,send_fn c,clock_fn d,sleep_fn e,log_fn f)
{f_open=a;f_read=b;f_send=c;f_clock=d;f_sleep=e;f_log=f;}
int wifi_io_open(uint32_t baud) {return f_open(baud);}
int wifi_io_read(unsigned ms) {return f_read(ms);}
int wifi_io_send(const uint8_t *p,unsigned n) {return f_send(p,n);}
uint32_t wifi_io_millis(void) {return f_clock();}
void wifi_io_sleep(unsigned ms) {f_sleep(ms);}
void wifi_io_stop(void) { }
void wifi_log(const char *p) {f_log(p);}
EXPORT int wifi_test_fetch(const wifi_settings *s,uint8_t *buf,unsigned cap,unsigned *size)
{return esp_fetch_package(s,buf,cap,size);}
EXPORT int wifi_test_stage(const uint8_t *p,unsigned n) {return wifi_stage_package(p,n);}
EXPORT int wifi_test_metadata(const uint8_t *p,size_t n,char *url,size_t cap,uint32_t *version,uint32_t *size)
{return wifi_metadata(p,n,url,cap,version,size);}
EXPORT int wifi_test_http(const uint8_t *data,unsigned size,int closed,uint8_t *out,unsigned cap,unsigned *length)
{
    wifi_http h;unsigned i;int result=0;
    wifi_http_init(&h,out,cap);
    for(i=0;i<size;++i) {result=wifi_http_feed(&h,data[i]);if(result<0)return -1;}
    if(closed)result=wifi_http_closed(&h)?1:-1;
    *length=(unsigned)h.size;return result;
}
