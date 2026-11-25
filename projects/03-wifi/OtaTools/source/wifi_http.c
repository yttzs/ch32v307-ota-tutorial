#include "wifi_http.h"
#include <string.h>

static int equal_ci(const char *a,const char *b,size_t n)
{
    while(n--) {unsigned x=(unsigned char)*a++,y=(unsigned char)*b++;if(x>='A'&&x<='Z')x+=32;if(y>='A'&&y<='Z')y+=32;if(x!=y)return 0;}
    return 1;
}
static int decimal(const char *p,uint32_t *value)
{
    uint32_t n=0;unsigned digits=0;
    while(*p==' '||*p=='\t')++p;
    while(*p>='0'&&*p<='9') {unsigned d=(unsigned)(*p++-'0');if(n>(0xFFFFFFFFu-d)/10)return 0;n=n*10+d;++digits;}
    while(*p==' '||*p=='\t')++p;
    if(!digits || *p)return 0;*value=n;return 1;
}
static int headers(wifi_http *h)
{
    char *p=h->header,*end=strstr(p,"\r\n");int have_length=0;
    if(!end || strncmp(p,"HTTP/1.",7) || end-p<12 || p[8]!=' ')return 0;
    if(p[9]<'0'||p[9]>'9'||p[10]<'0'||p[10]>'9'||p[11]<'0'||p[11]>'9')return 0;
    h->status=(unsigned)(p[9]-'0')*100+(unsigned)(p[10]-'0')*10+(unsigned)(p[11]-'0');
    p=end+2;
    while(*p && !(p[0]=='\r'&&p[1]=='\n')) {
        char *colon,*value;uint32_t n;
        end=strstr(p,"\r\n");if(!end)return 0;*end=0;
        colon=strchr(p,':');if(!colon)return 0;value=colon+1;while(*value==' '||*value=='\t')++value;
        if(colon-p==14 && equal_ci(p,"Content-Length",14)) {
            if(!decimal(value,&n) || (have_length&&n!=h->content_length))return 0;
            h->content_length=n;have_length=1;
        } else if(colon-p==17 && equal_ci(p,"Transfer-Encoding",17)) {
            if(!equal_ci(value,"chunked",7) || value[7])return 0;h->chunked=1;
        } else if(colon-p==8 && equal_ci(p,"Location",8)) {
            size_t len=strlen(value);if(len>=sizeof(h->location))return 0;memcpy(h->location,value,len+1);
        } else if(colon-p==16 && equal_ci(p,"Content-Encoding",16)) {
            if(*value && !equal_ci(value,"identity",8))return 0;
        }
        p=end+2;
    }
    if(h->status>=300 && h->status<400) {h->done=1;return h->location[0]!=0;}
    if(h->status!=200)return 0;
    if(h->chunked) {h->state=2;return 1;}
    if(have_length) {if(h->content_length>h->capacity)return 0;h->remaining=h->content_length;h->state=1;if(!h->remaining)h->done=1;}
    else h->state=7; /* Connection-close body; package header/CRC still required. */
    return 1;
}
void wifi_http_init(wifi_http *h,uint8_t *body,size_t capacity)
{
    memset(h,0,sizeof(*h));h->body=body;h->capacity=capacity;
}
static int append(wifi_http *h,uint8_t byte)
{
    if(h->size>=h->capacity)return 0;h->body[h->size++]=byte;return 1;
}
int wifi_http_feed(wifi_http *h,uint8_t byte)
{
    if(h->error)return -1;if(h->done)return 1;
    switch(h->state) {
    case 0:
        if(h->header_used+1>=sizeof(h->header))goto bad;
        h->header[h->header_used++]=(char)byte;h->header[h->header_used]=0;
        if(h->header_used>=4 && !memcmp(h->header+h->header_used-4,"\r\n\r\n",4))if(!headers(h))goto bad;
        break;
    case 1:
        if(!append(h,byte))goto bad;if(!--h->remaining)h->done=1;break;
    case 2: /* Chunk-size line, with optional extension. */
        if(h->line_used+1>=sizeof(h->line))goto bad;
        h->line[h->line_used++]=(char)byte;
        if(byte=='\n') {
            uint32_t n=0;unsigned i=0,digits=0;
            if(h->line_used<2 || h->line[h->line_used-2]!='\r')goto bad;
            h->line[h->line_used-2]=0;
            while(h->line[i] && h->line[i]!=';') {
                unsigned c=(unsigned char)h->line[i++],v;
                if(c>='0'&&c<='9')v=c-'0';else if(c>='a'&&c<='f')v=c-'a'+10;else if(c>='A'&&c<='F')v=c-'A'+10;else goto bad;
                if(n>(0xFFFFFFFFu-v)/16)goto bad;n=n*16+v;++digits;
            }
            if(!digits || n>h->capacity-h->size)goto bad;
            h->line_used=0;h->remaining=n;h->state=n?3:6;
        }
        break;
    case 3:if(!append(h,byte))goto bad;if(!--h->remaining)h->state=4;break;
    case 4:if(byte!='\r')goto bad;h->state=5;break;
    case 5:if(byte!='\n')goto bad;h->state=2;break;
    case 6: /* Zero chunk, optional trailers, then empty CRLF. */
        if(h->line_used+1>=sizeof(h->line))goto bad;h->line[h->line_used++]=(char)byte;
        if(byte=='\n') {if(h->line_used<2||h->line[h->line_used-2]!='\r')goto bad;if(h->line_used==2)h->done=1;h->line_used=0;}
        break;
    case 7:if(!append(h,byte))goto bad;break;
    default:goto bad;
    }
    return h->done?1:0;
bad:h->error=1;return -1;
}
int wifi_http_closed(wifi_http *h)
{
    if(!h->error && h->state==7)h->done=1;
    if(!h->done)h->error=1;return h->done&&!h->error;
}

/* Small bounded JSON tokenizer: keep object ownership instead of searching
   unscoped substrings such as an error message containing "url". */
typedef struct {int start,end,parent;char type;} token;
static int tokenize(const char *p,size_t size,token *t,int cap)
{
    size_t i=0;int count=0,parent=-1;
    while(i<size) {
        char c=p[i];int n;
        if(c==' '||c=='\t'||c=='\r'||c=='\n'||c==':'||c==','){++i;continue;}
        if(c=='}'||c==']') {if(parent<0 || (c=='}'&&t[parent].type!='{') || (c==']'&&t[parent].type!='['))return -1;t[parent].end=(int)++i;parent=t[parent].parent;continue;}
        if(count>=cap)return -1;n=count++;t[n].start=(int)i;t[n].end=-1;t[n].parent=parent;t[n].type=c;
        if(c=='{'||c=='[') {parent=n;++i;continue;}
        if(c=='"') {
            ++i;t[n].start=(int)i;
            while(i<size && p[i]!='"') {if((unsigned char)p[i]<32)return -1;if(p[i]=='\\'){if(++i>=size)return -1;}++i;}
            if(i>=size)return -1;t[n].end=(int)i++;
        } else {
            t[n].type='n';while(i<size && p[i]!=','&&p[i]!='}'&&p[i]!=']'&&p[i]!=' '&&p[i]!='\r'&&p[i]!='\n')++i;
            if((int)i==t[n].start)return -1;t[n].end=(int)i;
        }
    }
    return parent<0?count:-1;
}
static int key(const char *p,token *t,int count,int parent,const char *name)
{
    int i=parent+1;
    while(i+1<count && t[i].parent==parent) {
        int value=i+1;
        if(t[i].type!='"'||t[value].parent!=parent)return -1;
        if((size_t)(t[i].end-t[i].start)==strlen(name) && !memcmp(p+t[i].start,name,strlen(name)))return value;
        i=value+1;
        while(i<count && t[i].start<t[value].end)++i;
    }
    return -1;
}
static int number(const char *p,token *t,int index,uint32_t *out)
{
    char temp[16];size_t n;
    if(index<0 || t[index].type!='n')return 0;n=(size_t)(t[index].end-t[index].start);
    if(n>=sizeof(temp))return 0;memcpy(temp,p+t[index].start,n);temp[n]=0;return decimal(temp,out);
}
static int string(const char *p,token *t,int index,char *out,size_t cap)
{
    int i;size_t n=0;
    if(index<0 || t[index].type!='"')return 0;
    for(i=t[index].start;i<t[index].end;++i) {
        unsigned char c=(unsigned char)p[i];
        if(c=='\\') {
            c=(unsigned char)p[++i];
            if(c=='u') {unsigned v=0,j;for(j=0;j<4;++j) {unsigned x=(unsigned char)p[++i];if(i>=t[index].end)return 0;if(x>='0'&&x<='9')x-='0';else if(x>='a'&&x<='f')x=x-'a'+10;else if(x>='A'&&x<='F')x=x-'A'+10;else return 0;v=v*16+x;}if(v<32||v>126)return 0;c=(unsigned char)v;}
            else if(c!='/'&&c!='\\'&&c!='"')return 0;
        }
        if(c<32 || n+1>=cap)return 0;out[n++]=(char)c;
    }
    out[n]=0;return 1;
}
int wifi_metadata(const uint8_t *json,size_t size,char *url,size_t cap,uint32_t *version,uint32_t *file_size)
{
    token t[96];const char *p=(const char *)json;int count,code,data,u,v,s;uint32_t status;
    count=tokenize(p,size,t,96);if(count<1||t[0].type!='{')return 0;
    code=key(p,t,count,0,"code");data=key(p,t,count,0,"data");
    if(!number(p,t,code,&status)||status||data<0||t[data].type!='{')return 0;
    u=key(p,t,count,data,"url");v=key(p,t,count,data,"version");s=key(p,t,count,data,"size");
    return string(p,t,u,url,cap) && (!strncmp(url,"http://",7)||!strncmp(url,"https://",8)) &&
        number(p,t,v,version)&&number(p,t,s,file_size)&&*file_size>0;
}
