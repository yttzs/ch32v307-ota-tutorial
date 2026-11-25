#include "ota.h"

uint32_t ota_crc32(const void *data, size_t size)
{
    const uint8_t *p=data;
    uint32_t crc=0xFFFFFFFFu;
    while (size--) {
        unsigned b;
        crc^=*p++;
        for (b=0;b<8;++b) crc=(crc>>1)^(0xEDB88320u&(0u-(crc&1u)));
    }
    return ~crc;
}
int ota_descriptor_valid(uint32_t offset)
{
    const ota_descriptor *d=(const ota_descriptor *)ota_flash_ptr(offset);
    return d->magic==OTA_MAGIC && d->format==2 && d->target==OTA_APP_OFFSET &&
        d->size>=4 && d->size<=OTA_APP_SIZE && d->version && d->version!=0xFFFFFFFFu &&
        d->commit==OTA_COMMIT && ota_crc32(d,24)==d->header_crc;
}
int ota_image_valid(uint32_t image_offset, uint32_t descriptor_offset)
{
    const ota_descriptor *d=(const ota_descriptor *)ota_flash_ptr(descriptor_offset);
    return ota_descriptor_valid(descriptor_offset) &&
        ota_crc32(ota_flash_ptr(image_offset),d->size)==d->crc;
}
int ota_save_descriptor(uint32_t offset, uint32_t size, uint32_t crc, uint32_t version)
{
    ota_descriptor d={OTA_MAGIC,2,OTA_APP_OFFSET,size,crc,version,0,OTA_COMMIT};
    const uint32_t *words=(const uint32_t *)&d;
    unsigned i;
    if ((offset!=OTA_INFO_OFFSET && offset!=OTA_STAGE_INFO_OFFSET) ||
        size<4 || size>OTA_APP_SIZE || !version || version==0xFFFFFFFFu) return 0;
    d.header_crc=ota_crc32(&d,24);
    if (!ota_erase_page(offset)) return 0;
    for (i=0;i<8;++i) if (!ota_program_word(offset+i*4,words[i])) return 0;
    return ota_descriptor_valid(offset);
}
/* Append-only records: phase, slot index, CRC32, commit. Torn records are
   skipped. No state-page erasure can turn COPY into a new DOWNLOAD request. */
uint32_t ota_state(void)
{
    uint32_t offset, phase=OTA_DONE;
    for (offset=0;offset<OTA_PAGE_SIZE;offset+=16) {
        const uint32_t *r=(const uint32_t *)ota_flash_ptr(OTA_STATE_OFFSET+offset);
        if (r[0]>=OTA_REQUEST && r[0]<=OTA_DONE && r[1]==offset/16 &&
            r[3]==OTA_COMMIT && ota_crc32(r,8)==r[2]) phase=r[0];
    }
    return phase;
}
int ota_state_append(uint32_t phase)
{
    uint32_t offset,next=0,record[4];
    int has_valid=0;
    unsigned i;
    if (phase<OTA_REQUEST || phase>OTA_DONE) return 0;
    if (ota_state()==phase) return 1;
    for (offset=0;offset<OTA_PAGE_SIZE;offset+=16) {
        const uint32_t *r=(const uint32_t *)ota_flash_ptr(OTA_STATE_OFFSET+offset);
        if (r[0]>=OTA_REQUEST && r[0]<=OTA_DONE && r[1]==offset/16 &&
            r[3]==OTA_COMMIT && ota_crc32(r,8)==r[2]) has_valid=1;
        if (r[0]!=OTA_ERASED_WORD || r[1]!=OTA_ERASED_WORD ||
            r[2]!=OTA_ERASED_WORD || r[3]!=OTA_ERASED_WORD)
            next=offset+16;
    }
    /* Factory FF filler is PROGRAMMED data on CH32, not erased storage.
       Initialize before the first committed record, then append exclusively
       into genuinely erased slots. Never erase committed COPY/DONE records. */
    if (!has_valid) {
        if (!ota_erase_page(OTA_STATE_OFFSET)) return 0;
        next=0;
    }
    if (next>=OTA_PAGE_SIZE) return 0;
    record[0]=phase; record[1]=next/16; record[2]=ota_crc32(record,8); record[3]=OTA_COMMIT;
    for (i=0;i<4;++i) if (!ota_program_word(OTA_STATE_OFFSET+next+i*4,record[i])) return 0;
    return ota_state()==phase;
}
int ota_request_update(void) { return ota_state_append(OTA_REQUEST); }

ota_result ota_boot_select(void)
{
    uint32_t phase=ota_state(), page, i;
    const ota_descriptor *stage=(const ota_descriptor *)ota_flash_ptr(OTA_STAGE_INFO_OFFSET);
    if (phase==OTA_REQUEST) return OTA_WAIT_SERIAL;
    if (phase!=OTA_COPY && ota_image_valid(OTA_APP_OFFSET,OTA_INFO_OFFSET)) return OTA_RUN_ACTIVE;
    if (!ota_image_valid(OTA_STAGE_OFFSET,OTA_STAGE_INFO_OFFSET)) return OTA_WAIT_SERIAL;
    /* Even if active descriptor writing was interrupted, a valid staged
       descriptor can verify the already-copied bytes without another erase. */
    if (ota_crc32(ota_flash_ptr(OTA_APP_OFFSET),stage->size)!=stage->crc) {
        for (page=0;page<OTA_APP_SIZE;page+=OTA_PAGE_SIZE) {
            if (!ota_erase_page(OTA_APP_OFFSET+page)) return OTA_FLASH_ERROR;
            for (i=page;i<page+OTA_PAGE_SIZE && i<stage->size;i+=4) {
                uint32_t word=0xFFFFFFFFu;
                unsigned b;
                const uint8_t *p=ota_flash_ptr(OTA_STAGE_OFFSET+i);
                for (b=0;b<4 && i+b<stage->size;++b)
                    word=(word&~(0xFFu<<(b*8)))|((uint32_t)p[b]<<(b*8));
                if (!ota_program_word(OTA_APP_OFFSET+i,word)) return OTA_FLASH_ERROR;
            }
            ota_copy_progress(page/OTA_PAGE_SIZE);
        }
    }
    if (ota_crc32(ota_flash_ptr(OTA_APP_OFFSET),stage->size)!=stage->crc) return OTA_FLASH_ERROR;
    if (!ota_image_valid(OTA_APP_OFFSET,OTA_INFO_OFFSET) ||
        ((const ota_descriptor *)ota_flash_ptr(OTA_INFO_OFFSET))->crc!=stage->crc ||
        ((const ota_descriptor *)ota_flash_ptr(OTA_INFO_OFFSET))->version!=stage->version) {
        if (!ota_save_descriptor(OTA_INFO_OFFSET,stage->size,stage->crc,stage->version)) return OTA_FLASH_ERROR;
    }
    if (!ota_state_append(OTA_DONE)) return OTA_FLASH_ERROR;
    return OTA_RUN_ACTIVE;
}
