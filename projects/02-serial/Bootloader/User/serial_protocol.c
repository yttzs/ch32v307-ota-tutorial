#include "serial_protocol.h"
#include <string.h>
static uint8_t rx[SERIAL_MAX_FRAME],cached_response[SERIAL_MAX_FRAME];
static unsigned used,cached_length;
static uint32_t expected_size,expected_crc,expected_version,written,cached_crc;
static uint16_t cached_seq;
static uint8_t cached_command;
static int receiving,reset_needed;
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24); }
static void put32(uint8_t *p,uint32_t n) { unsigned i; for(i=0;i<4;++i)p[i]=(uint8_t)(n>>(8*i)); }
static unsigned reply(uint8_t *out,uint8_t cmd,uint16_t seq,uint32_t status,const uint8_t *data,unsigned length)
{
    unsigned payload=length+4;
    out[0]=0x55;out[1]=0xAA;out[2]=cmd|0x80;out[3]=(uint8_t)seq;out[4]=(uint8_t)(seq>>8);
    out[5]=(uint8_t)payload;out[6]=(uint8_t)(payload>>8);put32(out+7,status);
    if(length)memcpy(out+11,data,length);
    put32(out+7+payload,ota_crc32(out+2,5+payload));
    return payload+11;
}
void serial_init(void)
{
    used=cached_length=0; receiving=reset_needed=0;written=0;
}
void serial_rx_timeout(void) { used=0; }
int serial_should_reset(void) { return reset_needed; }

static unsigned handle(uint8_t *out,unsigned length)
{
    uint8_t cmd=rx[2],body[32];
    uint16_t seq=(uint16_t)(rx[3]|(rx[4]<<8));
    const uint8_t *p=rx+7;
    uint32_t request_crc=get32(p+length),status=ST_OK,i;
    unsigned body_size=0,n;
    if (ota_crc32(rx+2,5+length)!=request_crc) return reply(out,cmd,seq,ST_BAD_CRC,0,0);
    if(cached_length && seq==cached_seq && cmd==cached_command && request_crc==cached_crc) {
        memcpy(out,cached_response,cached_length);return cached_length;
    }
    switch(cmd) {
    case CMD_HELLO:
        if(length) {status=ST_BAD_LENGTH;break;}
        put32(body,2);put32(body+4,SERIAL_MAX_DATA);put32(body+8,OTA_APP_SIZE);put32(body+12,ota_state());
        put32(body+16,ota_image_valid(OTA_APP_OFFSET,OTA_INFO_OFFSET)?
            ((const ota_descriptor *)ota_flash_ptr(OTA_INFO_OFFSET))->version:0);
        body_size=20;break;
    case CMD_BEGIN:
        if(length!=12) {status=ST_BAD_LENGTH;break;}
        if(get32(p)<4 || get32(p)>OTA_APP_SIZE || !get32(p+8) || get32(p+8)==0xFFFFFFFFu) {status=ST_BAD_LENGTH;break;}
        if(ota_state()!=OTA_REQUEST) {status=ST_BAD_STATE;break;}
        receiving=0;
        /* Invalidate prior staged descriptor BEFORE erasing any staged bytes. */
        if(!ota_erase_page(OTA_STAGE_INFO_OFFSET)) {status=ST_FLASH_ERROR;break;}
        for(i=0;i<OTA_APP_SIZE;i+=OTA_PAGE_SIZE) if(!ota_erase_page(OTA_STAGE_OFFSET+i)) break;
        if(i!=OTA_APP_SIZE) {status=ST_FLASH_ERROR;break;}
        expected_size=get32(p);expected_crc=get32(p+4);expected_version=get32(p+8);written=0;receiving=1;
        put32(body,0);body_size=4;break;
    case CMD_DATA:
        if(length<=4 || length>SERIAL_MAX_PAYLOAD) {status=ST_BAD_LENGTH;break;}
        if(!receiving) {status=ST_BAD_STATE;break;}
        if(get32(p)!=written) {status=ST_BAD_OFFSET;break;}
        n=length-4;
        if(n>expected_size-written || ((n&3u) && written+n!=expected_size)) {status=ST_BAD_LENGTH;break;}
        for(i=0;i<n;i+=4) {
            unsigned b;
            uint32_t word=0xFFFFFFFFu;
            for(b=0;b<4 && i+b<n;++b) word=(word&~(0xFFu<<(8*b)))|((uint32_t)p[4+i+b]<<(8*b));
            if(!ota_program_word(OTA_STAGE_OFFSET+written+i,word)) break;
        }
        if(i<n) {status=ST_FLASH_ERROR;receiving=0;break;}
        written+=n;put32(body,written);body_size=4;break;
    case CMD_END:
        if(length) {status=ST_BAD_LENGTH;break;}
        if(!receiving || written!=expected_size) {status=ST_BAD_STATE;break;}
        if(ota_crc32(ota_flash_ptr(OTA_STAGE_OFFSET),expected_size)!=expected_crc) {status=ST_IMAGE_CRC;break;}
        if(!ota_save_descriptor(OTA_STAGE_INFO_OFFSET,expected_size,expected_crc,expected_version) ||
           !ota_state_append(OTA_COPY)) {status=ST_FLASH_ERROR;break;}
        put32(body,expected_crc);put32(body+4,expected_version);body_size=8;
        receiving=0;reset_needed=1;break;
    default: status=ST_BAD_COMMAND;break;
    }
    n=reply(out,cmd,seq,status,body,body_size);
    cached_seq=seq;cached_command=cmd;cached_crc=request_crc;cached_length=n;
    memcpy(cached_response,out,n);return n;
}

unsigned serial_feed(uint8_t byte,uint8_t *response)
{
    unsigned length;
    if(!used) {if(byte==0x55)rx[used++]=byte;return 0;}
    if(used==1) {if(byte==0xAA)rx[used++]=byte;else used=(byte==0x55)?1:0;return 0;}
    rx[used++]=byte;
    if(used<7)return 0;
    length=rx[5]|((unsigned)rx[6]<<8);
    if(length>SERIAL_MAX_PAYLOAD) {used=0;return 0;}
    if(used<length+11)return 0;
    used=0;return handle(response,length);
}
