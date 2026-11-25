/* Runs the actual firmware ota.c against a 1->0 Flash model, with reset injection. */
#include "ota.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static union { uint32_t align; uint8_t data[OTA_TOTAL_SIZE]; } memory;
static uint8_t factory[OTA_TOTAL_SIZE], pending[OTA_TOTAL_SIZE];
static jmp_buf power_loss;
static unsigned operation, cut_at;
static int fail_write, fail_erase;
static unsigned tests;

const uint8_t *ota_flash_ptr(uint32_t offset)
{
    assert(offset < OTA_TOTAL_SIZE);
    return memory.data + offset;
}
static void tick(void)
{
    ++operation;
    if (cut_at && operation == cut_at) longjmp(power_loss, 1);
}
int ota_erase_page(uint32_t offset)
{
    assert(offset >= OTA_APP_OFFSET && offset < OTA_APP_OFFSET + OTA_APP_SIZE);
    assert(offset % OTA_PAGE_SIZE == 0);
    if (fail_erase) return 0;
    memset(memory.data + offset, 0xFF, OTA_PAGE_SIZE / 2); tick();
    memset(memory.data + offset + OTA_PAGE_SIZE / 2, 0xFF, OTA_PAGE_SIZE / 2); tick();
    return 1;
}
int ota_program_word(uint32_t offset, uint32_t value)
{
    unsigned b;
    assert(offset % 4 == 0);
    assert((offset >= OTA_APP_OFFSET && offset + 4 <= OTA_APP_OFFSET + OTA_APP_SIZE) || offset == OTA_STATE_OFFSET);
    if (fail_write) return 0;
    for (b = 0; b < 4; ++b) {
        uint8_t byte = (uint8_t)(value >> (8*b));
        assert((memory.data[offset+b] & byte) == byte);
        memory.data[offset+b] &= byte;
        if (b == 1 || b == 3) tick();
    }
    return 1;
}
void ota_copy_progress(uint32_t page) { assert(page < 12); }

static void load(const uint8_t *image)
{
    memcpy(memory.data, image, sizeof(memory.data));
    operation = cut_at = 0;
    fail_write = fail_erase = 0;
}
static void check_new(void)
{
    const ota_manifest *m = (const ota_manifest *)(memory.data + OTA_INFO_OFFSET);
    assert(ota_crc32(memory.data + OTA_APP_OFFSET, m->new_size) == m->new_crc);
    assert(memcmp(memory.data, factory, OTA_BOOT_SIZE) == 0);
    assert(memcmp(memory.data + OTA_STAGE_OFFSET, factory + OTA_STAGE_OFFSET, OTA_APP_SIZE + OTA_PAGE_SIZE) == 0);
    ++tests;
}
static void fix_header(void)
{
    ota_manifest *m = (ota_manifest *)(memory.data + OTA_INFO_OFFSET);
    m->header_crc = ota_crc32(m, offsetof(ota_manifest, header_crc));
}

int main(void)
{
    FILE *file = fopen("dist/factory_v1_with_v2.bin", "rb");
    unsigned total, cut;
    assert(file);
    assert(fread(factory, 1, sizeof(factory), file) == sizeof(factory));
    fclose(file);
    assert(ota_crc32("123456789", 9) == 0xCBF43926u);
    load(factory);
    assert(ota_boot_select() == OTA_RUN_OLD && operation == 0);
    assert(ota_request_update());
    memcpy(pending, memory.data, sizeof(pending));
    operation = 0;
    assert(ota_boot_select() == OTA_RUN_NEW);
    total = operation;
    check_new();
    operation = 0;
    assert(ota_boot_select() == OTA_RUN_NEW && operation == 0);
    ++tests;
    for (cut = 1; cut <= total; ++cut) {
        load(pending); cut_at = cut;
        if (setjmp(power_loss) == 0) {
            (void)ota_boot_select();
            assert(!"expected injected power loss");
        }
        cut_at = 0;
        assert(ota_boot_select() == OTA_RUN_NEW);
        check_new();
    }
    /* Torn request half-word write must still result in pending update. */
    for (cut = 1; cut <= 2; ++cut) {
        load(factory); cut_at = cut;
        if (setjmp(power_loss) == 0) (void)ota_request_update();
        cut_at = 0;
        assert(ota_boot_select() == OTA_RUN_NEW); check_new();
    }
    load(pending); memory.data[OTA_STAGE_OFFSET + 1] ^= 1;
    assert(ota_boot_select() == OTA_RUN_OLD && operation == 0); ++tests;
    memory.data[OTA_APP_OFFSET + 1] ^= 1;
    assert(ota_boot_select() == OTA_BAD_IMAGE && operation == 0); ++tests;
    load(factory); memory.data[OTA_INFO_OFFSET + 4] ^= 1;
    assert(ota_boot_select() == OTA_BAD_IMAGE && !ota_request_update() && operation == 0); ++tests;
    load(factory); ((ota_manifest *)(memory.data + OTA_INFO_OFFSET))->new_size = OTA_APP_SIZE + 1;
    fix_header(); assert(ota_boot_select() == OTA_BAD_IMAGE && operation == 0); ++tests;
    load(factory); ((ota_manifest *)(memory.data + OTA_INFO_OFFSET))->new_size = 0;
    fix_header(); assert(ota_boot_select() == OTA_BAD_IMAGE && operation == 0); ++tests;
    load(factory); fail_write = 1; assert(!ota_request_update());
    assert(ota_boot_select() == OTA_RUN_OLD); ++tests;
    load(pending); fail_erase = 1; assert(ota_boot_select() == OTA_FLASH_ERROR);
    fail_erase = 0; assert(ota_boot_select() == OTA_RUN_NEW); check_new();
    load(pending); fail_write = 1; assert(ota_boot_select() == OTA_FLASH_ERROR);
    fail_write = 0; assert(ota_boot_select() == OTA_RUN_NEW); check_new();
    /* Unaligned length and maximum-size image exercise final word and boundary. */
    for (cut = 0; cut < 2; ++cut) {
        ota_manifest *m;
        unsigned i;
        load(pending); m = (ota_manifest *)(memory.data + OTA_INFO_OFFSET);
        m->new_size = cut ? OTA_APP_SIZE : 4097;
        for (i = 0; i < m->new_size; ++i) memory.data[OTA_STAGE_OFFSET+i] = (uint8_t)(i*17u+3u);
        m->new_crc = ota_crc32(memory.data+OTA_STAGE_OFFSET, m->new_size);
        fix_header(); assert(ota_boot_select() == OTA_RUN_NEW);
        assert(memcmp(memory.data+OTA_APP_OFFSET, memory.data+OTA_STAGE_OFFSET, m->new_size) == 0);
        if (!cut) assert(memory.data[OTA_APP_OFFSET+4097] == 0xFF);
        ++tests;
    }
    printf("PASS: %u checks; reset recovery after each of %u half-write/partial-erase steps; corruption, bounds, Flash errors, max/odd sizes\n", tests, total);
    return 0;
}
