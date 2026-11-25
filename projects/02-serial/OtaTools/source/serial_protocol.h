#ifndef SERIAL_PROTOCOL_H
#define SERIAL_PROTOCOL_H
#include "ota.h"
#define SERIAL_MAX_DATA 256u
#define SERIAL_MAX_PAYLOAD (SERIAL_MAX_DATA+4u)
#define SERIAL_MAX_FRAME (SERIAL_MAX_PAYLOAD+11u)
enum { CMD_HELLO=1,CMD_BEGIN=2,CMD_DATA=3,CMD_END=4 };
enum { ST_OK=0,ST_BAD_COMMAND=1,ST_BAD_LENGTH=2,ST_BAD_CRC=3,ST_BAD_STATE=4,
       ST_BAD_OFFSET=5,ST_FLASH_ERROR=6,ST_IMAGE_CRC=7 };
void serial_init(void);
/* Returns a response length. Wire: 55 AA cmd seq:u16 len:u16 payload crc32. */
unsigned serial_feed(uint8_t byte, uint8_t *response);
void serial_rx_timeout(void);
int serial_should_reset(void);
#endif
