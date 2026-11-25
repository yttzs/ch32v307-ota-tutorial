#include "board.h"

void board_init(void)
{
    GPIO_InitTypeDef gpio = {0};
    SystemCoreClockUpdate();
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOC, ENABLE);
    /* Preload HIGH before switching to output: active-low LEDs remain off. */
    GPIO_SetBits(GPIOC, GPIO_Pin_0 | GPIO_Pin_1);
    gpio.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1;
    gpio.GPIO_Speed = GPIO_Speed_2MHz;
    gpio.GPIO_Mode = GPIO_Mode_Out_PP;
    GPIO_Init(GPIOC, &gpio);
    gpio.GPIO_Pin = GPIO_Pin_3;
    gpio.GPIO_Mode = GPIO_Mode_IPU;
    GPIO_Init(GPIOC, &gpio);
}

void board_delay_ms(uint32_t ms)
{
    /* Polling only; no timer IRQ crosses the Bootloader/APP boundary. */
    while (ms--) {
        SysTick->CTLR = 0;
        SysTick->SR = 0;
        SysTick->CNT = 0;
        SysTick->CMP = SystemCoreClock / 8000u;
        SysTick->CTLR = (1u << 4) | (1u << 5) | 1u; /* HCLK/8, compare */
        while (!(SysTick->SR & 1u)) { }
        SysTick->CTLR = 0;
    }
}

void board_led(unsigned version)
{
    GPIO_SetBits(GPIOC, GPIO_Pin_0 | GPIO_Pin_1);
    if (version == 1) GPIO_ResetBits(GPIOC, GPIO_Pin_0);
    if (version == 2) GPIO_ResetBits(GPIOC, GPIO_Pin_1);
}

void board_error(void)
{
    for (;;) {
        board_led(1); board_delay_ms(150);
        board_led(0); board_delay_ms(150);
    }
}

const uint8_t *ota_flash_ptr(uint32_t offset)
{
    return (const uint8_t *)(OTA_FLASH_BASE + offset);
}

int ota_erase_page(uint32_t offset)
{
    FLASH_Status result;
    if ((offset & (OTA_PAGE_SIZE - 1u)) ||
        !((offset >= OTA_APP_OFFSET && offset < OTA_STAGE_OFFSET + OTA_APP_SIZE) ||
          offset == OTA_INFO_OFFSET || offset == OTA_STAGE_INFO_OFFSET || offset == OTA_STATE_OFFSET))
        return 0;
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_WRPRTERR);
    result = FLASH_ErasePage(OTA_FLASH_BASE + offset);
    FLASH_Lock();
    return result == FLASH_COMPLETE;
}

int ota_program_word(uint32_t offset, uint32_t value)
{
    FLASH_Status result;
    if ((offset & 3u) ||
        !(offset >= OTA_APP_OFFSET && offset <= OTA_TOTAL_SIZE - 4u))
        return 0;
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_EOP | FLASH_FLAG_WRPRTERR);
    result = FLASH_ProgramWord(OTA_FLASH_BASE + offset, value);
    FLASH_Lock();
    return result == FLASH_COMPLETE &&
        *(const volatile uint32_t *)(OTA_FLASH_BASE + offset) == value;
}

void ota_copy_progress(uint32_t page)
{
    board_led((page & 1u) ? 0 : 1);
    /* Intentional demo delay: makes the interrupted-power test practical. */
    board_delay_ms(200);
}
