#ifndef SERIAL_OTA_CORE_H
#define SERIAL_OTA_CORE_H
#include <stdint.h>
#include <stddef.h>
#define OTA_FLASH_BASE 0x08000000u
#define OTA_BOOT_SIZE 0x4000u
#define OTA_APP_OFFSET 0x4000u
#define OTA_APP_SIZE 0xC000u
#define OTA_STAGE_OFFSET 0x10000u
#define OTA_INFO_OFFSET 0x1C000u
#define OTA_STATE_OFFSET 0x1D000u
#define OTA_STAGE_INFO_OFFSET 0x1E000u
#define OTA_TOTAL_SIZE 0x1F000u
#define OTA_PAGE_SIZE 0x1000u
#define OTA_MAGIC 0x3241544Fu
#define OTA_COMMIT 0xA55AA55Au
#define OTA_ERASED_WORD 0xE339E339u /* CH32V30x logical read value after erase */
#define OTA_REQUEST 1u
#define OTA_COPY 2u
#define OTA_DONE 3u
typedef struct {
    uint32_t magic, format, target, size, crc, version, header_crc, commit;
} ota_descriptor;
typedef enum { OTA_RUN_ACTIVE=1, OTA_WAIT_SERIAL=0, OTA_FLASH_ERROR=-1 } ota_result;
const uint8_t *ota_flash_ptr(uint32_t offset);
int ota_erase_page(uint32_t offset);
int ota_program_word(uint32_t offset, uint32_t value);
void ota_copy_progress(uint32_t page);
uint32_t ota_crc32(const void *data, size_t size);
int ota_descriptor_valid(uint32_t offset);
int ota_image_valid(uint32_t image_offset, uint32_t descriptor_offset);
int ota_save_descriptor(uint32_t offset, uint32_t size, uint32_t crc, uint32_t version);
uint32_t ota_state(void);
int ota_state_append(uint32_t phase);
int ota_request_update(void);
ota_result ota_boot_select(void);
#endif
