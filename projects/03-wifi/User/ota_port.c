#include "ch32v30x.h"
#include <rtthread.h>
#include <rthw.h>
#include "ota.h"
#include "ota_port.h"

void ota_board_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);
    GPIO_SetBits(GPIOC, GPIO_Pin_0 | GPIO_Pin_1);
    gpio.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1;
    gpio.GPIO_Speed = GPIO_Speed_2MHz;
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOC, &gpio);
    gpio.GPIO_Pin = GPIO_Pin_3;
    gpio.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOC, &gpio);
}

void ota_led(unsigned version)
{
    GPIO_SetBits(GPIOC, GPIO_Pin_0 | GPIO_Pin_1);
    if (version == 1) GPIO_ResetBits(GPIOC, GPIO_Pin_0);
    if (version == 2) GPIO_ResetBits(GPIOC, GPIO_Pin_1);
}

void ota_error(void)
{
    for (;;) {
        ota_led(1); rt_thread_mdelay(150);
        ota_led(0); rt_thread_mdelay(150);
    }
}

const uint8_t *ota_flash_ptr(uint32_t offset)
{
    return (const uint8_t *)(OTA_FLASH_BASE + offset);
}

/* APP writes only its append-only request journal; no APP code is erased here. */
int ota_program_word(uint32_t offset, uint32_t value)
{
    FLASH_Status status;
    rt_base_t level;
    if (offset < OTA_STATE_OFFSET || offset > OTA_STATE_OFFSET + OTA_PAGE_SIZE - 4u || (offset & 3u)) return 0;
    level = rt_hw_interrupt_disable();
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_WRPRTERR);
    status = FLASH_ProgramWord(OTA_FLASH_BASE + offset, value);
    FLASH_Lock();
    rt_hw_interrupt_enable(level);
    return status == FLASH_COMPLETE &&
        *(const volatile uint32_t *)(OTA_FLASH_BASE + offset) == value;
}

/* Only Bootloader has permission to erase/copy APP. */
int ota_erase_page(uint32_t offset)
{
    FLASH_Status status;
    rt_base_t level;
    if (offset != OTA_STATE_OFFSET) return 0;
    level = rt_hw_interrupt_disable();
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_WRPRTERR);
    status = FLASH_ErasePage(OTA_FLASH_BASE + offset);
    FLASH_Lock();
    rt_hw_interrupt_enable(level);
    return status == FLASH_COMPLETE;
}
void ota_copy_progress(uint32_t page) { (void)page; }
