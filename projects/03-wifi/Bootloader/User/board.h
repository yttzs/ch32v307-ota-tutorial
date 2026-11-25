#ifndef BUTTON_BOARD_H
#define BUTTON_BOARD_H
#include "ch32v30x.h"
#include "ota.h"
void board_init(void);
void board_delay_ms(uint32_t ms);
void board_led(unsigned version);
void board_error(void) __attribute__((noreturn));
#endif
