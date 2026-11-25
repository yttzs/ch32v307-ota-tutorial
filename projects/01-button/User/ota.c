#include "ota.h"

uint32_t ota_crc32(const void *bytes, size_t length)
{
    const uint8_t *p = bytes;
    uint32_t crc = 0xFFFFFFFFu;
    while (length--) {
        unsigned bit;
        crc ^= *p++;
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

static const ota_manifest *manifest(void)
{
    return (const ota_manifest *)ota_flash_ptr(OTA_INFO_OFFSET);
}

int ota_manifest_valid(void)
{
    const ota_manifest *m = manifest();
    return m->magic == OTA_MAGIC && m->format == 1u &&
        m->app_offset == OTA_APP_OFFSET && m->capacity == OTA_APP_SIZE &&
        m->old_size >= 4u && m->old_size <= OTA_APP_SIZE &&
        m->new_size >= 4u && m->new_size <= OTA_APP_SIZE &&
        m->new_version == 2u &&
        ota_crc32(m, offsetof(ota_manifest, header_crc)) == m->header_crc;
}

static int image_matches(uint32_t offset, uint32_t size, uint32_t crc)
{
    return ota_crc32(ota_flash_ptr(offset), size) == crc;
}

int ota_request_update(void)
{
    const ota_manifest *m = manifest();
    if (!ota_manifest_valid() ||
        !image_matches(OTA_STAGE_OFFSET, m->new_size, m->new_crc))
        return 0;
    /* Any non-erased value is pending, including a torn half-word write.
       This flag is NEVER cleared during copying. A valid new APP completes it. */
    if (*(const uint32_t *)ota_flash_ptr(OTA_STATE_OFFSET) != 0xFFFFFFFFu)
        return 1;
    if (!ota_program_word(OTA_STATE_OFFSET, 0u))
        return 0;
    return *(const uint32_t *)ota_flash_ptr(OTA_STATE_OFFSET) != 0xFFFFFFFFu;
}

ota_result ota_boot_select(void)
{
    const ota_manifest *m = manifest();
    uint32_t page, i;
    int old_valid, requested;
    if (!ota_manifest_valid())
        return OTA_BAD_IMAGE;
    /* Never erase an already valid new APP on later resets. */
    if (image_matches(OTA_APP_OFFSET, m->new_size, m->new_crc))
        return OTA_RUN_NEW;
    old_valid = image_matches(OTA_APP_OFFSET, m->old_size, m->old_crc);
    requested = *(const uint32_t *)ota_flash_ptr(OTA_STATE_OFFSET) != 0xFFFFFFFFu;
    if (old_valid && !requested)
        return OTA_RUN_OLD;
    /* Validate the complete staged image BEFORE the first destructive action. */
    if (!image_matches(OTA_STAGE_OFFSET, m->new_size, m->new_crc))
        return old_valid ? OTA_RUN_OLD : OTA_BAD_IMAGE;
    for (page = 0; page < OTA_APP_SIZE; page += OTA_PAGE_SIZE) {
        if (!ota_erase_page(OTA_APP_OFFSET + page))
            return OTA_FLASH_ERROR;
        for (i = page; i < page + OTA_PAGE_SIZE && i < m->new_size; i += 4) {
            uint32_t word = 0xFFFFFFFFu;
            unsigned b;
            const uint8_t *source = ota_flash_ptr(OTA_STAGE_OFFSET + i);
            for (b = 0; b < 4 && i + b < m->new_size; ++b)
                word = (word & ~(0xFFu << (b * 8))) | ((uint32_t)source[b] << (b * 8));
            if (!ota_program_word(OTA_APP_OFFSET + i, word))
                return OTA_FLASH_ERROR;
        }
        ota_copy_progress(page / OTA_PAGE_SIZE);
    }
    return image_matches(OTA_APP_OFFSET, m->new_size, m->new_crc)
        ? OTA_RUN_NEW : OTA_BAD_IMAGE;
}
