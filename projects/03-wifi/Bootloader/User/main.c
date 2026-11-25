#include "board.h"
#include "esp_wifi.h"
#include "ch32v30x_usart.h"
#include "wifi_config.generated.h"
#include <string.h>

#if !WIFI_PROBE_ONLY
static uint8_t package_buffer[OTA_APP_SIZE+sizeof(ota_descriptor)];
static const wifi_settings settings={WIFI_SSID,WIFI_PASSWORD,BEMFA_UID,BEMFA_TOPIC,BEMFA_DEVICE_TYPE,WIFI_HTTPS_DOWNLOAD};
#endif
void SW_Handler(void) __attribute__((interrupt("WCH-Interrupt-fast")));
void SW_Handler(void)
{
    __asm volatile ("li a6, 0x4000\n\tjr a6" ::: "memory");for (;;) { }
}
static void console_init(void)
{
    GPIO_InitTypeDef g={0};USART_InitTypeDef u={0};
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_GPIOA|RCC_APB2Periph_USART1,ENABLE);
    g.GPIO_Pin=GPIO_Pin_9;g.GPIO_Speed=GPIO_Speed_50MHz;g.GPIO_Mode=GPIO_Mode_AF_PP;GPIO_Init(GPIOA,&g);
    g.GPIO_Pin=GPIO_Pin_10;g.GPIO_Mode=GPIO_Mode_IN_FLOATING;GPIO_Init(GPIOA,&g);
    u.USART_BaudRate=115200;u.USART_WordLength=USART_WordLength_8b;u.USART_StopBits=USART_StopBits_1;
    u.USART_Parity=USART_Parity_No;u.USART_HardwareFlowControl=USART_HardwareFlowControl_None;u.USART_Mode=USART_Mode_Rx|USART_Mode_Tx;
    USART_Init(USART1,&u);USART_Cmd(USART1,ENABLE);
}
static void run_app(void)
{
    wifi_io_stop();board_led(0);SysTick->CTLR=0;SysTick->SR=0;
    while(USART_GetFlagStatus(USART1,USART_FLAG_TC)==RESET) { }
    USART_Cmd(USART1,DISABLE);RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1,DISABLE);
    __asm volatile ("fence.i" ::: "memory");
    NVIC_ClearPendingIRQ(Software_IRQn);NVIC_EnableIRQ(Software_IRQn);NVIC_SetPendingIRQ(Software_IRQn);__enable_irq();for (;;) { }
}
static void attempt(void)
{
#if WIFI_PROBE_ONLY
    wifi_log("WIFI_PROBE_ONLY");(void)esp_probe();wifi_log("PROBE_FINISHED: use PROBE to repeat or RUN to start APP");
#else
    unsigned size;
    wifi_log("WIFI_OTA_START");
    if(!esp_fetch_package(&settings,package_buffer,sizeof(package_buffer),&size)) {wifi_log("WIFI_DOWNLOAD_FAILED: old APP preserved; RETRY or RUN");return;}
    wifi_io_stop();wifi_log("PACKAGE_VALIDATE_AND_STAGE");
    if(!wifi_stage_package(package_buffer,size)) {wifi_log("PACKAGE_OR_FLASH_REJECTED: old APP preserved");return;}
    wifi_log("PACKAGE_COMMITTED: reset then install APP");
    while(USART_GetFlagStatus(USART1,USART_FLAG_TC)==RESET) { }
    NVIC_SystemReset();for (;;) { }
#endif
}
int main(void)
{
    char line[24];unsigned used=0;uint32_t last=0;
    __disable_irq();board_init();console_init();
    wifi_log("CH32_WIFI_BOOT USART2=PA2/PA3 USART1_LOG=115200");
#if !WIFI_PROBE_ONLY
    if(ota_boot_select()==OTA_RUN_ACTIVE)run_app();
#endif
    attempt();
    for (;;) {
        if(USART_GetFlagStatus(USART1,USART_FLAG_RXNE)!=RESET) {
            int c=(uint8_t)USART_ReceiveData(USART1);
            if(c=='\r'||c=='\n') {
                line[used]=0;
                if(!strcmp(line,"PROBE")) {(void)esp_probe();wifi_log("PROBE_FINISHED");}
                else if(!strcmp(line,"RETRY"))attempt();
                else if(!strcmp(line,"RUN")&&ota_image_valid(OTA_APP_OFFSET,OTA_INFO_OFFSET)) {
                    if(ota_state_append(OTA_DONE))run_app();
                }
                used=0;
            } else if(c>=32&&c<127&&used+1<sizeof(line))line[used++]=(char)c;
        }
        /* Probe initializes the free-running tick; no SysTick IRQ is enabled. */
        if((uint32_t)(wifi_io_millis()-last)>=300) {last=wifi_io_millis();board_led(GPIO_ReadOutputDataBit(GPIOC,GPIO_Pin_0)==Bit_SET?1:0);}
    }
}
