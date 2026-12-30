#pragma once
#include <stdint.h>
#include <stddef.h>

#define PROTO_HEAD1 0xAAU
#define PROTO_HEAD2 0x55U
#define PROTO_FRAME_LEN 8U
#define PROTO_CRC_LEN 6U // Number of bytes covered by CRC

typedef enum
{
    CMD_LED_SET = 0x01,
    CMD_SERVO_SET = 0x02, /* reserved, rejected by Robot_Post */
    CMD_HALT = 0x10,      /* latched stop */
    CMD_RESET = 0x11,     /* clear to idle only */
    CMD_RUN = 0x12,       /* 1..60 RPM, renew within COMMAND_LEASE_MS */
    CMD_SNAPSHOT = 0x13,
    CMD_HOME = 0x14, /* yaw home using the Hall input */
    CMD_STOP = 0x15, /* normal stop, returns to idle without the halt latch */
    CMD_DISINFECT_SET = 0x16 /* guarded auxiliary MOS output, value 0/1 */
} Protocol_Cmd;
typedef struct
{
    Protocol_Cmd cmd;
    uint8_t id;
    uint16_t value;
} ProtocolMessage;

uint16_t Protocol_Crc16(const uint8_t *data, size_t len);
