#pragma once
#include "protocol.h"
#include <stdbool.h>

// One zero-initialized instance per byte stream.
typedef struct
{
    uint8_t frame[PROTO_FRAME_LEN];
    uint8_t used;
    uint32_t ok, crcError, invalid;
} ProtocolParser;

bool Protocol_Feed(ProtocolParser *p, uint8_t byte, ProtocolMessage *out);
