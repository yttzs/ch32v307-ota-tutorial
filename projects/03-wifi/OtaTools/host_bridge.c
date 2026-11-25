/* Host-only Flash model. Links the exact firmware ota.c + serial_protocol.c. */
#include "ota.h"
#include "serial_protocol.h"
#include <assert.h>
#include <setjmp.h>
#include <string.h>
#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT
#endif
static uint32_t flash_words[OTA_TOTAL_SIZE/4];
static uint8_t programmed[OTA_TOTAL_SIZE/2];
#define MEMORY ((uint8_t *)flash_words)
static unsigned operations,cutoff;
static int fail_flash;
static jmp_buf reset_point;
static void tick(void) { ++operations;if(cutoff && operations==cutoff)longjmp(reset_point,1); }
const uint8_t *ota_flash_ptr(uint32_t offset) { assert(offset<OTA_TOTAL_SIZE);return MEMORY+offset; }
int ota_erase_page(uint32_t offset)
{
    assert(!(offset&0xFFF));
    unsigned i;
    assert((offset>=OTA_APP_OFFSET && offset<OTA_INFO_OFFSET) || offset==OTA_INFO_OFFSET || offset==OTA_STAGE_INFO_OFFSET || offset==OTA_STATE_OFFSET);
    if(fail_flash)return 0;
    for(i=0;i<OTA_PAGE_SIZE;i+=2) {
        MEMORY[offset+i]=0x39;MEMORY[offset+i+1]=0xE3;programmed[(offset+i)/2]=0;
        if(i+2==OTA_PAGE_SIZE/2)tick();
    }
    tick();return 1;
}
int ota_program_word(uint32_t offset,uint32_t value)
{
    unsigned i;
    assert(!(offset&3) && offset>=OTA_APP_OFFSET && offset+4<=OTA_TOTAL_SIZE);
    if(fail_flash)return 0;
    if(programmed[offset/2] || programmed[offset/2+1])return 0;
    for(i=0;i<4;++i) {
        uint8_t byte=(uint8_t)(value>>(8*i));
        MEMORY[offset+i]=byte;
        if(i==1 || i==3) {programmed[(offset+i)/2]=1;tick();}
    }
    return 1;
}
void ota_copy_progress(uint32_t page) { assert(page<12); }
EXPORT void host_load(const uint8_t *data,unsigned size)
{
    unsigned i;
    assert(size==OTA_TOTAL_SIZE);memcpy(MEMORY,data,size);operations=cutoff=0;fail_flash=0;serial_init();
    for(i=0;i<size;i+=2)programmed[i/2]=(data[i]!=0x39 || data[i+1]!=0xE3);
}
EXPORT void host_read(uint32_t offset,uint8_t *out,unsigned size)
{
    assert(offset+size<=OTA_TOTAL_SIZE);memcpy(out,MEMORY+offset,size);
}
EXPORT unsigned host_feed(const uint8_t *data,unsigned size,uint8_t *out)
{
    unsigned i,total=0;
    for(i=0;i<size;++i)total+=serial_feed(data[i],out+total);
    return total;
}
EXPORT int host_request(void) {return ota_request_update();}
EXPORT int host_boot(void) {return ota_boot_select();}
EXPORT int host_pending_reset(void) {return serial_should_reset();}
EXPORT unsigned host_operations(void) {return operations;}
EXPORT void host_corrupt(unsigned offset,uint8_t mask) {assert(offset<OTA_TOTAL_SIZE);MEMORY[offset]^=mask;}
EXPORT void host_fail(int enable) {fail_flash=enable;}
EXPORT int host_fault_boot(unsigned at)
{
    int result;
    operations=0;cutoff=at;
    if(setjmp(reset_point)) {cutoff=0;return -99;}
    result=ota_boot_select();cutoff=0;return result;
}
EXPORT int host_fault_request(unsigned at)
{
    int result;
    operations=0;cutoff=at;
    if(setjmp(reset_point)) {cutoff=0;return -99;}
    result=ota_request_update();cutoff=0;return result;
}
