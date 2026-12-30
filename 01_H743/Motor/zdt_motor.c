#include "zdt_motor.h"
#include <limits.h>

static ZdtResult exchange(const ZdtMotor *m, uint8_t *cmd, size_t n, uint8_t *reply, size_t len)
{
    if (!m || !m->transfer || !m->address) return ZDT_ARGUMENT;
    cmd[0] = m->address;
    ZdtResult r = m->transfer(m->port, cmd, n, reply, len);
    if (r != ZDT_OK) return r;
    if (reply[0] != m->address || reply[1] != cmd[1] || reply[len - 1] != 0x6B) return ZDT_FRAME;
    return ZDT_OK;
}

static ZdtResult command(const ZdtMotor *m, uint8_t *cmd, size_t len)
{
    uint8_t ack[4];
    ZdtResult r = exchange(m, cmd, len, ack, sizeof ack);
    if (r != ZDT_OK) return r;
    return ack[2] == 0x02 ? ZDT_OK : ZDT_REJECT;
}

ZdtResult Zdt_Enable(const ZdtMotor *m, bool enable)
{
    uint8_t cmd[] = {0, 0xF3, 0xAB, enable, 0, 0x6B};
    return command(m, cmd, sizeof cmd);
}

ZdtResult Zdt_Stop(const ZdtMotor *m)
{
    uint8_t cmd[] = {0, 0xFE, 0x98, 0, 0x6B};
    return command(m, cmd, sizeof cmd);
}

ZdtResult Zdt_ResetPositionToZero(const ZdtMotor *m)
{
    /* Emm_V5_Reset_CurPos_To_Zero from the vendor reference driver. */
    uint8_t cmd[] = {0, 0x0A, 0x6D, 0x6B};
    return command(m, cmd, sizeof cmd);
}

ZdtResult Zdt_Speed(const ZdtMotor *m, int16_t rpm, uint8_t acc)
{
    if (rpm == 0) return Zdt_Stop(m);
    if (rpm < -5000 || rpm > 5000) return ZDT_ARGUMENT;
    uint16_t mag = rpm < 0 ? -rpm : rpm;
    uint8_t cmd[] = {0, 0xF6, rpm < 0, mag >> 8, (uint8_t)mag, acc, 0, 0x6B};
    return command(m, cmd, sizeof cmd);
}

ZdtResult Zdt_Relative(const ZdtMotor *m, int32_t pulses, uint16_t rpm, uint8_t acc)
{
    if (!pulses || !rpm || rpm > 5000) return ZDT_ARGUMENT;
    uint32_t p = pulses < 0 ? 0u - (uint32_t)pulses : (uint32_t)pulses;
    uint8_t cmd[] = {0,
                     0xFD,
                     pulses < 0,
                     rpm >> 8,
                     (uint8_t)rpm,
                     acc,
                     p >> 24,
                     (uint8_t)(p >> 16),
                     (uint8_t)(p >> 8),
                     (uint8_t)p,
                     0,
                     0,
                     0x6B};
    /* ACK 丢失时不知道电机是否已执行，不能自动重发相对位移。 */
    return command(m, cmd, sizeof cmd);
}

ZdtResult Zdt_Position(const ZdtMotor *m, int32_t *raw)
{
    if (!raw) return ZDT_ARGUMENT;
    uint8_t cmd[] = {0, 0x36, 0x6B}, reply[8];
    ZdtResult r = exchange(m, cmd, sizeof cmd, reply, sizeof reply);
    if (r != ZDT_OK) return r;
    uint32_t mag = 0;
    for (unsigned i = 3; i < 7; ++i)
        mag = (mag << 8) | reply[i];
    if (reply[2] > 1 || mag > INT32_MAX) return ZDT_FRAME;
    *raw = reply[2] ? -(int32_t)mag : (int32_t)mag;
    return ZDT_OK;
}
