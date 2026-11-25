#include "board.h"

void SW_Handler(void) __attribute__((interrupt("WCH-Interrupt-fast")));
void SW_Handler(void)
{
    /* WCH official IAP uses software interrupt -> APP _start -> mret.
       The APP startup reinitializes gp/sp/data/bss/mtvec/SystemInit. */
    __asm volatile ("li a6, 0x4000\n\tjr a6" ::: "memory");
    for (;;) { }
}

int main(void)
{
    ota_result result;
    __disable_irq();
    board_init();
    result = ota_boot_select();
    if (result != OTA_RUN_OLD && result != OTA_RUN_NEW)
        board_error();
    board_led(0);
    SysTick->CTLR = 0;
    SysTick->SR = 0;
    __asm volatile ("fence.i" ::: "memory");
    NVIC_ClearPendingIRQ(Software_IRQn);
    NVIC_EnableIRQ(Software_IRQn);
    NVIC_SetPendingIRQ(Software_IRQn);
    __enable_irq();
    for (;;) { }
}
