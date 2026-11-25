#include "board.h"
#include "serial_protocol.h"

void SW_Handler(void) __attribute__((interrupt("WCH-Interrupt-fast")));
void SW_Handler(void)
{
    __asm volatile ("li a6, 0x4000\n\tjr a6" ::: "memory");
    for (;;) { }
}
static void uart_init(void)
{
    GPIO_InitTypeDef gpio={0};
    USART_InitTypeDef uart={0};
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA|RCC_APB2Periph_USART1,ENABLE);
    gpio.GPIO_Pin=GPIO_Pin_9;gpio.GPIO_Speed=GPIO_Speed_50MHz;gpio.GPIO_Mode=GPIO_Mode_AF_PP;GPIO_Init(GPIOA,&gpio);
    gpio.GPIO_Pin=GPIO_Pin_10;gpio.GPIO_Mode=GPIO_Mode_IN_FLOATING;GPIO_Init(GPIOA,&gpio);
    uart.USART_BaudRate=115200;uart.USART_WordLength=USART_WordLength_8b;
    uart.USART_StopBits=USART_StopBits_1;uart.USART_Parity=USART_Parity_No;
    uart.USART_HardwareFlowControl=USART_HardwareFlowControl_None;
    uart.USART_Mode=USART_Mode_Rx|USART_Mode_Tx;
    USART_Init(USART1,&uart);USART_Cmd(USART1,ENABLE);
}
static void run_app(void)
{
    board_led(0);SysTick->CTLR=0;SysTick->SR=0;
    USART_Cmd(USART1,DISABLE);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1,DISABLE);
    __asm volatile ("fence.i" ::: "memory");
    NVIC_ClearPendingIRQ(Software_IRQn);NVIC_EnableIRQ(Software_IRQn);NVIC_SetPendingIRQ(Software_IRQn);
    __enable_irq();for (;;) { }
}
int main(void)
{
    uint8_t response[SERIAL_MAX_FRAME];
    uint32_t last_rx,last_blink,now,ticks_ms;
    ota_result result;
    __disable_irq();board_init();
    result=ota_boot_select();
    if(result==OTA_RUN_ACTIVE)run_app();
    /* Failed copies keep their durable COPY record; reset retries them.
       Receiving is still available for diagnostics/restarting the download. */
    if(ota_state()==OTA_DONE || GPIO_ReadInputDataBit(GPIOC,GPIO_Pin_3)==Bit_RESET)
        (void)ota_request_update();
    uart_init();serial_init();
    /* Free-running counter. Never delay 1ms while receiving at 115200:
       a byte arrives every ~87us and the UART has no packet-sized FIFO. */
    SysTick->CTLR=0;SysTick->CNT=0;SysTick->CMP=~(uint64_t)0;SysTick->SR=0;SysTick->CTLR=1;
    ticks_ms=SystemCoreClock/8000u;last_rx=last_blink=0;
    for (;;) {
        if(USART_GetFlagStatus(USART1,USART_FLAG_RXNE)!=RESET) {
            unsigned n=serial_feed((uint8_t)USART_ReceiveData(USART1),response),i;
            last_rx=(uint32_t)SysTick->CNT;
            for(i=0;i<n;++i) {
                while(USART_GetFlagStatus(USART1,USART_FLAG_TXE)==RESET) { }
                USART_SendData(USART1,response[i]);
            }
            if(n && serial_should_reset()) {
                while(USART_GetFlagStatus(USART1,USART_FLAG_TC)==RESET) { }
                NVIC_SystemReset();for (;;) { }
            }
        }
        now=(uint32_t)SysTick->CNT;
        if((uint32_t)(now-last_rx)>=ticks_ms*200u) {serial_rx_timeout();last_rx=now;}
        if((uint32_t)(now-last_blink)>=ticks_ms*300u) {
            last_blink=now;board_led((GPIO_ReadOutputDataBit(GPIOC,GPIO_Pin_0)==Bit_SET)?1:0);
        }
    }
}
