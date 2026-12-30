#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* Emm_V5.0 串口模式，固定尾字节 6B，即时执行，要求命令应答。
 * 只由主控任务访问同一总线。ACK 表示驱动器接受命令，不代表已经到位。 */
typedef enum
{
    ZDT_OK,
    ZDT_ARGUMENT,
    ZDT_IO,
    ZDT_TIMEOUT,
    ZDT_FRAME,
    ZDT_REJECT
} ZdtResult;
typedef ZdtResult (*ZdtTransfer)(void *port, const uint8_t *tx, size_t n, uint8_t *rx,
                                 size_t expected);
typedef struct
{
    ZdtTransfer transfer;
    void *port;
    uint8_t address;
} ZdtMotor;

ZdtResult Zdt_Enable(const ZdtMotor *motor, bool enable);
ZdtResult Zdt_Speed(const ZdtMotor *motor, int16_t rpm, uint8_t acceleration);
ZdtResult Zdt_Relative(const ZdtMotor *motor, int32_t pulses, uint16_t rpm, uint8_t acceleration);
ZdtResult Zdt_Stop(const ZdtMotor *motor);
/* Clear the current encoder position. The Emm_V5 driver must acknowledge it. */
ZdtResult Zdt_ResetPositionToZero(const ZdtMotor *motor);
/* 返回带符号的原始位置计数，单位依驱动器固件而定。 */
ZdtResult Zdt_Position(const ZdtMotor *motor, int32_t *raw);
