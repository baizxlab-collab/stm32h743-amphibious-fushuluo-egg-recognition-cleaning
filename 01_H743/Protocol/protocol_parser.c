#include "protocol_parser.h"
#include "protocol.h"
#include <stdint.h>
#include <string.h>

static inline uint16_t ReadLE16(const uint8_t *b)
{
    return (uint16_t)(b[0] | ((uint16_t)b[1] << 8));
}

// On CRC failure retain the earliest embedded header, or a trailing AA.
static inline void Resync(ProtocolParser *p)
{
    uint8_t *f = p->frame;
    for (unsigned i = 1; i + 1U < PROTO_FRAME_LEN; ++i)
    {
        if (f[i] == PROTO_HEAD1 && f[i + 1U] == PROTO_HEAD2)
        {
            p->used = PROTO_FRAME_LEN - i;
            memmove(f, f + i, p->used);
            return;
        }
    }
    p->used = (f[PROTO_FRAME_LEN - 1U] == PROTO_HEAD1) ? 1U : 0U;
    if (p->used) f[0] = PROTO_HEAD1;
}

// Syntax and range checks only. Never drive hardware from this function.
static inline bool Decode(const uint8_t *f, ProtocolMessage *out)
{
    uint16_t value = ReadLE16(&f[4]);
    if (f[3] != 0U) return false;
    switch (f[2])
    {
    case CMD_LED_SET:
        if (value > 1U) return false;
        break;
    case CMD_SNAPSHOT:
    case CMD_HALT:
    case CMD_RESET:
    case CMD_HOME:
    case CMD_STOP:
        if (value != 0U) return false;
        break;
    case CMD_DISINFECT_SET:
        if (value > 1U) return false;
        break;
    case CMD_RUN:
        if (value == 0U || value > 60U) return false;
        break;
    default:
        return false;
    }
    out->cmd = (Protocol_Cmd)f[2];
    out->id = f[3];
    out->value = value;
    return true;
}

bool Protocol_Feed(ProtocolParser *p, uint8_t byte, ProtocolMessage *out)
{
    uint8_t *f = p->frame;

    switch (p->used)
    {
    case 0:
        if (byte == PROTO_HEAD1)
        {
            f[p->used++] = byte;
        }
        return false;

    case 1:
        if (byte == PROTO_HEAD2)
        {
            f[p->used++] = byte;
        }
        else if (byte != PROTO_HEAD1)
        {
            p->used = 0;
        }
        return false;

    default:
        f[p->used++] = byte;

        if (p->used < PROTO_FRAME_LEN)
        {
            return false;
        }
    }

    if (Protocol_Crc16(f, PROTO_CRC_LEN) != ReadLE16(&f[6]))
    {
        p->crcError++;
        Resync(p);
        return false;
    }

    p->used = 0;

    if (!Decode(f, out))
    {
        p->invalid++;
        return false;
    }
    p->ok++;
    return true;
}
