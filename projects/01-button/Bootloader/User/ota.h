#ifndef BUTTON_OTA_H
#define BUTTON_OTA_H
#include <stddef.h>
#include <stdint.h>

/* Offsets in the code alias at 0; Flash programming uses 0x08000000 + offset. */
#define OTA_FLASH_BASE  0x08000000u
#define OTA_BOOT_SIZE   0x00004000u
#define OTA_APP_OFFSET  0x00004000u
#define OTA_APP_SIZE    0x0000C000u
#define OTA_STAGE_OFFSET 0x00010000u
#define OTA_INFO_OFFSET  0x0001C000u
#define OTA_STATE_OFFSET 0x0001D000u
#define OTA_TOTAL_SIZE   0x0001E000u
#define OTA_PAGE_SIZE    0x1000u
#define OTA_MAGIC       0x3141544Fu /* little endian "OTA1" */

typedef struct {
    uint32_t magic, format, app_offset, capacity;
    uint32_t old_size, old_crc, new_size, new_crc, new_version, header_crc;
} ota_manifest;
typedef char ota_manifest_size_check[(sizeof(ota_manifest) == 40) ? 1 : -1];

typedef enum {
    OTA_RUN_OLD = 1, OTA_RUN_NEW = 2,
    OTA_BAD_IMAGE = -1, OTA_FLASH_ERROR = -2
} ota_result;

/* Device and host tests implement these same four HAL functions. */
const uint8_t *ota_flash_ptr(uint32_t offset);
int ota_erase_page(uint32_t offset);
int ota_program_word(uint32_t offset, uint32_t value);
void ota_copy_progress(uint32_t page);

uint32_t ota_crc32(const void *bytes, size_t length);
int ota_manifest_valid(void);
int ota_request_update(void);
ota_result ota_boot_select(void);
#endif
