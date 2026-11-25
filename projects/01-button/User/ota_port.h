#ifndef RTTHREAD_OTA_PORT_H
#define RTTHREAD_OTA_PORT_H
void ota_board_init(void);
void ota_led(unsigned version);
void ota_error(void) __attribute__((noreturn));
#endif
