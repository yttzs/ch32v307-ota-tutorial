#include "board.h"
#include "esp_wifi.h"
#include "ch32v30x_dma.h"
#include "ch32v30x_usart.h"
static uint8_t dma_rx[2048];
static uint32_t wraps,consumed,ticks_per_ms;
static int overflow;

static uint32_t ticks(void) {return (uint32_t)SysTick->CNT;}
uint32_t wifi_io_millis(void) {return ticks()/(ticks_per_ms?ticks_per_ms:1000u);}
void wifi_io_sleep(unsigned ms)
{
    uint32_t start=ticks();while((uint32_t)(ticks()-start)<ms*ticks_per_ms) { }
}
int wifi_io_open(uint32_t baud)
{
    GPIO_InitTypeDef gpio={0};USART_InitTypeDef uart={0};DMA_InitTypeDef dma={0};
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA,ENABLE);
    RCC_APB1PeriphClockCmd(RCC_APB1Periph_USART2,ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1,ENABLE);
    USART_Cmd(USART2,DISABLE);DMA_Cmd(DMA1_Channel6,DISABLE);
    gpio.GPIO_Pin=GPIO_Pin_2;gpio.GPIO_Speed=GPIO_Speed_50MHz;gpio.GPIO_Mode=GPIO_Mode_AF_PP;GPIO_Init(GPIOA,&gpio);
    gpio.GPIO_Pin=GPIO_Pin_3;gpio.GPIO_Mode=GPIO_Mode_IN_FLOATING;GPIO_Init(GPIOA,&gpio);
    uart.USART_BaudRate=baud;uart.USART_WordLength=USART_WordLength_8b;uart.USART_StopBits=USART_StopBits_1;
    uart.USART_Parity=USART_Parity_No;uart.USART_HardwareFlowControl=USART_HardwareFlowControl_None;
    uart.USART_Mode=USART_Mode_Rx|USART_Mode_Tx;USART_Init(USART2,&uart);
    DMA_DeInit(DMA1_Channel6);dma.DMA_PeripheralBaseAddr=(uint32_t)&USART2->DATAR;
    dma.DMA_MemoryBaseAddr=(uint32_t)dma_rx;dma.DMA_DIR=DMA_DIR_PeripheralSRC;dma.DMA_BufferSize=sizeof(dma_rx);
    dma.DMA_PeripheralInc=DMA_PeripheralInc_Disable;dma.DMA_MemoryInc=DMA_MemoryInc_Enable;
    dma.DMA_PeripheralDataSize=DMA_PeripheralDataSize_Byte;dma.DMA_MemoryDataSize=DMA_MemoryDataSize_Byte;
    dma.DMA_Mode=DMA_Mode_Circular;dma.DMA_Priority=DMA_Priority_VeryHigh;dma.DMA_M2M=DMA_M2M_Disable;
    DMA_Init(DMA1_Channel6,&dma);DMA_ClearFlag(DMA1_FLAG_GL6);
    wraps=consumed=0;overflow=0;DMA_Cmd(DMA1_Channel6,ENABLE);
    (void)USART2->STATR;(void)USART2->DATAR;USART_DMACmd(USART2,USART_DMAReq_Rx,ENABLE);USART_Cmd(USART2,ENABLE);
    ticks_per_ms=SystemCoreClock/8000u;
    SysTick->CTLR=0;SysTick->CNT=0;SysTick->CMP=~(uint64_t)0;SysTick->SR=0;SysTick->CTLR=1;
    return 1;
}
int wifi_io_read(unsigned timeout_ms)
{
    uint32_t start=ticks();
    do {
        uint32_t head,produced;
        if(overflow)return -2;
        if(DMA_GetFlagStatus(DMA1_FLAG_TC6)!=RESET) {DMA_ClearFlag(DMA1_FLAG_TC6);++wraps;}
        head=(sizeof(dma_rx)-DMA_GetCurrDataCounter(DMA1_Channel6))%sizeof(dma_rx);
        if(DMA_GetFlagStatus(DMA1_FLAG_TC6)!=RESET) {
            DMA_ClearFlag(DMA1_FLAG_TC6);++wraps;head=(sizeof(dma_rx)-DMA_GetCurrDataCounter(DMA1_Channel6))%sizeof(dma_rx);
        }
        produced=wraps*sizeof(dma_rx)+head;
        if((uint32_t)(produced-consumed)>sizeof(dma_rx)) {overflow=1;wifi_log("UART2_DMA_OVERFLOW");return -2;}
        if(produced!=consumed)return dma_rx[consumed++%sizeof(dma_rx)];
    } while((uint32_t)(ticks()-start)<timeout_ms*ticks_per_ms);
    return -1;
}
int wifi_io_send(const uint8_t *data,unsigned length)
{
    unsigned i;
    for(i=0;i<length;++i) {
        uint32_t start=ticks();
        while(USART_GetFlagStatus(USART2,USART_FLAG_TXE)==RESET)if((uint32_t)(ticks()-start)>1000*ticks_per_ms)return 0;
        USART_SendData(USART2,data[i]);
    }
    return 1;
}
void wifi_io_stop(void)
{
    DMA_Cmd(DMA1_Channel6,DISABLE);USART_DMACmd(USART2,USART_DMAReq_Rx,DISABLE);USART_Cmd(USART2,DISABLE);
}
void wifi_log(const char *text)
{
    while(*text) {while(USART_GetFlagStatus(USART1,USART_FLAG_TXE)==RESET) { }USART_SendData(USART1,(uint8_t)*text++);}
    while(USART_GetFlagStatus(USART1,USART_FLAG_TXE)==RESET) { }USART_SendData(USART1,'\r');
    while(USART_GetFlagStatus(USART1,USART_FLAG_TXE)==RESET) { }USART_SendData(USART1,'\n');
}
