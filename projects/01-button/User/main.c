#include "ch32v30x.h"
#include <rtthread.h>
#include <rthw.h>
#include "ota.h"
#include "ota_port.h"
#ifndef APP_VERSION
#define APP_VERSION 1
#endif

/* Existing RT-Thread main thread: leave SysTick and scheduler enabled. */
int main(void)
{
    unsigned stable = 0;
    int released = 0;
    ota_board_init();
    ota_led(APP_VERSION);
    rt_kprintf("\r\nButton IAP APP V%d, linked at 0x4000\r\n", APP_VERSION);
    for (;;) {
        rt_thread_mdelay(10);
        if (GPIO_ReadInputDataBit(GPIOC, GPIO_Pin_3) == Bit_SET) {
            stable = 0;
            released = 1;
        } else if (released && ++stable >= 4) {
            if (!ota_request_update()) ota_error();
            rt_hw_interrupt_disable();
            __asm volatile ("fence.i" ::: "memory");
            NVIC_SystemReset();
            for (;;) { }
        }
    }
}
