#include "esp_wifi.h"
#include "wifi_http.h"
#include <string.h>

static int passive;
static int socket_closed;
static wifi_http http;
static char command[1536],current_url[1024],host[160],path[1024];

static char *append_text(char *p,char *end,const char *s)
{
    while(*s) {if(p>=end)return 0;*p++=*s++;}*p=0;return p;
}
static char *append_number(char *p,char *end,unsigned n)
{
    char reverse[11];unsigned i=0;
    do {reverse[i++]=(char)('0'+n%10);n/=10;}while(n);
    while(i) {if(p>=end)return 0;*p++=reverse[--i];}*p=0;return p;
}
static int send_text(const char *p) {return wifi_io_send((const uint8_t *)p,(unsigned)strlen(p));}
static int wait_token(const char *token,unsigned timeout)
{
    char tail[96];unsigned used=0;uint32_t start=wifi_io_millis();
    socket_closed=0;
    tail[0]=0;
    while((uint32_t)(wifi_io_millis()-start)<timeout) {
        int c=wifi_io_read(20);
        if(c==-2)return 0;if(c<0)continue;
        if(used+1>=sizeof(tail)) {memmove(tail,tail+1,--used);}
        tail[used++]=(char)c;tail[used]=0;
        if(strstr(tail,token))return 1;
        if(strstr(tail,"CLOSED")) {socket_closed=1;return 0;}
        if(strstr(tail,"ERROR")||strstr(tail,"FAIL")||strstr(tail,"busy"))return 0;
    }
    return 0;
}
static void drain(void)
{
    unsigned i;for(i=0;i<4096;++i)if(wifi_io_read(10)<0)break;
}
static int at(const char *s,unsigned timeout)
{
    drain();return send_text(s)&&wait_token("OK",timeout);
}
unsigned esp_probe(void)
{
    const uint32_t bauds[]={115200,9600,57600,38400};unsigned i;
    for(i=0;i<sizeof(bauds)/sizeof(bauds[0]);++i) {
        if(!wifi_io_open(bauds[i]))continue;
        wifi_io_sleep(80);drain();
        if(send_text("AT\r\n")&&wait_token("OK",900)) {
            (void)at("ATE0\r\n",1000);
            wifi_log(i==0?"ESP_AT_OK BAUD=115200":i==1?"ESP_AT_OK BAUD=9600":i==2?"ESP_AT_OK BAUD=57600":"ESP_AT_OK BAUD=38400");
            /* GMR query tests basic firmware command support; raw output is
               intentionally not forwarded to avoid leaking unrelated URCs. */
            {
                char line[128];unsigned n=0;uint32_t start=wifi_io_millis();int ok=0;
                drain();send_text("AT+GMR\r\n");
                while((uint32_t)(wifi_io_millis()-start)<2000) {
                    int c=wifi_io_read(20);if(c<0)continue;
                    if(c=='\n') {
                        line[n]=0;
                        if(!strncmp(line,"AT version",10)||!strncmp(line,"SDK version",11)||
                           !strncmp(line,"compile time",12)||!strncmp(line,"Bin version",11))wifi_log(line);
                        if(!strcmp(line,"OK")) {ok=1;break;}n=0;
                    } else if(c>=32 && c<127 && n+1<sizeof(line))line[n++]=(char)c;
                }
                wifi_log(ok?"ESP_GMR_OK":"ESP_GMR_UNAVAILABLE");
            }
            wifi_log(at("AT+CIPRECVMODE=1\r\n",1500)?"ESP_PASSIVE_SUPPORTED":"ESP_PASSIVE_UNAVAILABLE");
            wifi_log(at("AT+CIPSSLCSNI?\r\n",1500)?"ESP_SSL_SNI_COMMAND_SUPPORTED":"ESP_SSL_SNI_COMMAND_UNAVAILABLE");
            return bauds[i];
        }
    }
    wifi_log("ESP_NO_AT_RESPONSE: check PA2->RX, PA3<-TX, GND and EN/power");return 0;
}
static int quoted(char *p,size_t cap,const char *text)
{
    size_t n=0;
    while(*text) {
        unsigned char c=(unsigned char)*text++;
        if(c<32)return 0;
        if(c=='"'||c=='\\') {if(n+1>=cap)return 0;p[n++]='\\';}
        if(n+1>=cap)return 0;p[n++]=(char)c;
    }
    p[n]=0;return 1;
}
static int url_encode(char *p,size_t cap,const char *text)
{
    static const char hex[]="0123456789ABCDEF";size_t n=0;
    while(*text) {
        unsigned c=(unsigned char)*text++;
        if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~') {
            if(n+1>=cap)return 0;p[n++]=(char)c;
        } else {if(n+3>=cap)return 0;p[n++]='%';p[n++]=hex[c>>4];p[n++]=hex[c&15];}
    }
    p[n]=0;return 1;
}
static int connect_wifi(const wifi_settings *s)
{
    char ssid[80],password[144];char *p,*end=command+sizeof(command)-1;
    if(!quoted(ssid,sizeof(ssid),s->ssid)||!quoted(password,sizeof(password),s->password))return 0;
    if(!at("AT+CWMODE_CUR=1\r\n",2000)&&!at("AT+CWMODE=1\r\n",2000))return 0;
    p=append_text(command,end,"AT+CWJAP_CUR=\"");if(!p)return 0;
    p=append_text(p,end,ssid);if(!p)return 0;p=append_text(p,end,"\",\"");if(!p)return 0;
    p=append_text(p,end,password);if(!p)return 0;if(!append_text(p,end,"\"\r\n"))return 0;
    wifi_log("WIFI_JOIN_START");
    if(!at(command,30000)) {
        /* Older ESP8266 AT uses CWJAP without _CUR. No credentials are logged. */
        memmove(command+8,command+12,strlen(command+12)+1); /* AT+CWJAP_CUR -> AT+CWJAP */
        if(!at(command,30000))return 0;
    }
    wifi_log("WIFI_JOIN_OK");
    if(!at("AT+CIPMUX=0\r\n",2000)||!at("AT+CIPMODE=0\r\n",2000))return 0;
    (void)at("AT+CIPDINFO=0\r\n",1500);
    passive=at("AT+CIPRECVMODE=1\r\n",1500);
    wifi_log(passive?"ESP_RX_PASSIVE":"ESP_RX_ACTIVE_DMA_RAM");return 1;
}
static int split_url(const char *url,unsigned *port,int *ssl)
{
    const char *p,*slash,*colon=0,*q;size_t n;
    if(!strncmp(url,"https://",8)) {*ssl=1;*port=443;p=url+8;}
    else if(!strncmp(url,"http://",7)) {*ssl=0;*port=80;p=url+7;}
    else return 0;
    slash=strchr(p,'/');if(!slash)slash=p+strlen(p);
    for(q=p;q<slash;++q) {if(*q==':')colon=q;if(*q=='@'||*q=='\r'||*q=='\n')return 0;}
    n=(size_t)((colon?colon:slash)-p);if(!n||n>=sizeof(host))return 0;memcpy(host,p,n);host[n]=0;
    if(colon) {
        unsigned nport=0;for(q=colon+1;q<slash;++q) {if(*q<'0'||*q>'9'||nport>6553)return 0;nport=nport*10+(unsigned)(*q-'0');}
        if(!nport||nport>65535)return 0;*port=nport;
    }
    if(strlen(slash)>=sizeof(path))return 0;strcpy(path,*slash?slash:"/");
    return !strchr(path,'\r')&&!strchr(path,'\n');
}
static int open_socket(const char *url)
{
    unsigned port;int ssl;char *p,*end=command+sizeof(command)-1;
    if(!split_url(url,&port,&ssl))return 0;
    (void)at("AT+CIPCLOSE\r\n",1000);
    if(ssl) {
        p=append_text(command,end,"AT+CIPSSLCSNI=\"");if(!p)return 0;
        p=append_text(p,end,host);if(!p||!append_text(p,end,"\"\r\n"))return 0;
        (void)at(command,1500); /* unsupported old AT still gets an SSL trial */
    }
    p=append_text(command,end,ssl?"AT+CIPSTART=\"SSL\",\"":"AT+CIPSTART=\"TCP\",\"");if(!p)return 0;
    p=append_text(p,end,host);if(!p)return 0;p=append_text(p,end,"\",");if(!p)return 0;
    p=append_number(p,end,port);if(!p||!append_text(p,end,"\r\n"))return 0;
    wifi_log(ssl?"SOCKET_SSL_START":"SOCKET_TCP_START");
    if(!at(command,20000)) {wifi_log("SOCKET_OPEN_FAILED: AT SSL/DNS/network capability must be checked");return 0;}
    return 1;
}
static int begin_get(void)
{
    char length_command[40];char *p,*end=command+sizeof(command)-1;
    p=append_text(command,end,"GET ");if(!p)return 0;p=append_text(p,end,path);if(!p)return 0;
    p=append_text(p,end," HTTP/1.1\r\nHost: ");if(!p)return 0;p=append_text(p,end,host);if(!p)return 0;
    p=append_text(p,end,"\r\nConnection: close\r\nAccept-Encoding: identity\r\nUser-Agent: CH32-IAP/1\r\n\r\n");if(!p)return 0;
    p=append_text(length_command,length_command+sizeof(length_command)-1,"AT+CIPSEND=");if(!p)return 0;
    p=append_number(p,length_command+sizeof(length_command)-1,(unsigned)strlen(command));if(!p)return 0;
    if(!append_text(p,length_command+sizeof(length_command)-1,"\r\n"))return 0;
    drain();if(!send_text(length_command)||!wait_token(">",3000))return 0;
    /* Parse incoming +IPD immediately; SEND OK and data may be interleaved. */
    return send_text(command);
}
static int read_count(unsigned *count)
{
    unsigned n=0,digits=0;int c;
    while((c=wifi_io_read(3000))>=0) {
        if(c==','||c==':') {if(!digits)return 0;*count=n;return 1;}
        if(c<'0'||c>'9'||n>100000)return 0;n=n*10+(unsigned)(c-'0');++digits;
    }
    return 0;
}
static int receive_http(void)
{
    uint32_t start=wifi_io_millis();
    while(!http.done && !http.error && (uint32_t)(wifi_io_millis()-start)<120000u) {
        unsigned n,i;
        if(passive) {
            if(!send_text("AT+CIPRECVDATA=1024\r\n"))return 0;
            if(!wait_token("+CIPRECVDATA:",1500)) {
                if(socket_closed)return wifi_http_closed(&http);
                wifi_io_sleep(30);continue;
            }
            if(!read_count(&n)||n>1024)return 0;
        } else {
            if(!wait_token("+IPD,",1500)) {
                /* For HTTP/1.0 close-delimited responses, CLOSED is consumed by
                   wait_token; finalize only this explicit body mode on timeout. */
                if(socket_closed)return wifi_http_closed(&http);
                continue;
            }
            if(!read_count(&n)||n>65535)return 0;
        }
        for(i=0;i<n;++i) {int c=wifi_io_read(3000);if(c<0)return 0;if(wifi_http_feed(&http,(uint8_t)c)<0)return 0;}
        if(passive) {
            if(!wait_token("OK",2000)&&!http.done) {
                if(socket_closed)return wifi_http_closed(&http);return 0;
            }
            if(!n)wifi_io_sleep(30);
        }
    }
    return http.done&&!http.error;
}
static int http_get(const char *url,uint8_t *buffer,unsigned capacity,unsigned *length)
{
    unsigned redirect;
    if(strlen(url)>=sizeof(current_url))return 0;strcpy(current_url,url);
    for(redirect=0;redirect<4;++redirect) {
        if(!open_socket(current_url))return 0;
        wifi_http_init(&http,buffer,capacity);
        if(!begin_get()||!receive_http()) {(void)at("AT+CIPCLOSE\r\n",1000);return 0;}
        (void)at("AT+CIPCLOSE\r\n",1000);
        if(http.status==200) {*length=(unsigned)http.size;return 1;}
        if(http.location[0]=='/') {
            char *p,*end=current_url+sizeof(current_url)-1;int ssl;unsigned port;
            /* Preserve current origin when Location is root-relative. */
            if(!split_url(current_url,&port,&ssl))return 0;
            p=append_text(current_url,end,ssl?"https://":"http://");if(!p)return 0;p=append_text(p,end,host);if(!p)return 0;
            if((ssl&&port!=443)||(!ssl&&port!=80)) {p=append_text(p,end,":");if(!p)return 0;p=append_number(p,end,port);if(!p)return 0;}
            if(!append_text(p,end,http.location))return 0;
        } else {if(strlen(http.location)>=sizeof(current_url))return 0;strcpy(current_url,http.location);}
        wifi_log("HTTP_REDIRECT");
    }
    return 0;
}
int esp_fetch_package(const wifi_settings *s,uint8_t *buffer,unsigned capacity,unsigned *size)
{
    char uid[200],topic[200],url[1024],*p,*end;uint32_t revision,expected_size;unsigned metadata_size;
    if(!esp_probe())return 0;
    if(!s->ssid[0]||!s->uid[0]||!s->topic[0]) {wifi_log("CONFIG_MISSING: fill wifi_config.local.json then rebuild Bootloader/factory");return 0;}
    if(!connect_wifi(s)) {wifi_log("WIFI_JOIN_FAILED");return 0;}
    if(!url_encode(uid,sizeof(uid),s->uid)||!url_encode(topic,sizeof(topic),s->topic))return 0;
    end=url+sizeof(url)-1;p=append_text(url,end,"https://apis.bemfa.com/vb/api/v1/firmwareVersion?openID=");if(!p)return 0;
    p=append_text(p,end,uid);if(!p)return 0;p=append_text(p,end,"&topic=");if(!p)return 0;p=append_text(p,end,topic);if(!p)return 0;
    p=append_text(p,end,"&deviceType=");if(!p)return 0;p=append_number(p,end,s->device_type);if(!p)return 0;
    if(s->https_download && !append_text(p,end,"&secure=true"))return 0;
    wifi_log("BEMFA_QUERY_START");
    if(!http_get(url,buffer,capacity<8192?capacity:8192,&metadata_size) ||
       !wifi_metadata(buffer,metadata_size,url,sizeof(url),&revision,&expected_size)) {wifi_log("BEMFA_METADATA_FAILED");return 0;}
    (void)revision; /* Cloud upload revision is not the APP's embedded version. */
    if(expected_size>capacity||expected_size<sizeof(ota_descriptor)+4) {wifi_log("BEMFA_SIZE_INVALID");return 0;}
    wifi_log("BEMFA_DOWNLOAD_START");
    if(!http_get(url,buffer,capacity,size)||*size!=expected_size) {wifi_log("HTTP_DOWNLOAD_LENGTH_OR_PARSE_FAILED");return 0;}
    wifi_log("BEMFA_DOWNLOAD_COMPLETE");return 1;
}
int wifi_stage_package(const uint8_t *package,unsigned size)
{
    ota_descriptor d;uint32_t page,i;
    if(size<sizeof(d)+4)return 0;memcpy(&d,package,sizeof(d));
    if(d.magic!=OTA_MAGIC||d.format!=2||d.target!=OTA_APP_OFFSET||d.commit!=OTA_COMMIT||
       d.size<4||d.size>OTA_APP_SIZE||d.size+sizeof(d)!=size||!d.version||d.version==0xFFFFFFFFu||
       ota_crc32(&d,24)!=d.header_crc||ota_crc32(package+sizeof(d),d.size)!=d.crc)return 0;
    if(!ota_erase_page(OTA_STAGE_INFO_OFFSET))return 0;
    for(page=0;page<OTA_APP_SIZE;page+=OTA_PAGE_SIZE)if(!ota_erase_page(OTA_STAGE_OFFSET+page))return 0;
    for(i=0;i<d.size;i+=4) {
        unsigned b;uint32_t word=0xFFFFFFFFu;
        for(b=0;b<4&&i+b<d.size;++b)word=(word&~(0xFFu<<(8*b)))|((uint32_t)package[sizeof(d)+i+b]<<(8*b));
        if(!ota_program_word(OTA_STAGE_OFFSET+i,word))return 0;
    }
    if(!ota_save_descriptor(OTA_STAGE_INFO_OFFSET,d.size,d.crc,d.version)||!ota_image_valid(OTA_STAGE_OFFSET,OTA_STAGE_INFO_OFFSET))return 0;
    return ota_state_append(OTA_COPY);
}
