#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "robot_config.h"

typedef struct
{
    int16_t x, y;
} Point;
typedef enum
{
    IDLE,
    CRUISE,
    AVOID,
    TRACK,
    HOLD,
    HALTED,
    FAULT
} Mode;
typedef struct
{
    Mode mode;
    uint32_t renewed, last_seen, turn_start;
    uint16_t speed;
    Point filtered, candidate, previous_step;
    bool seen, pending;
    uint8_t stable;
} Motion;
typedef struct
{
    int16_t left, right; /* RPM */
    Point step;          /* 仅当前周期的相对位移，禁止重复消费 */
} Setpoint;

/* K230/h743_link.py 发送 A5 5A xLE16 yLE16 CRC16/MODBUS。
 * 坐标为 320 × 240 像素，FFFF/FFFF 表示当前帧丢失目标。 */
typedef struct
{
    uint8_t buf[8], used;
} VisionStream;
bool Vision_Feed(VisionStream *s, uint8_t byte, Point *out);
void Motion_Run(Motion *m, uint16_t rpm, uint32_t now);
void Motion_Stop(Motion *m, Mode reason);
Setpoint Motion_Tick(Motion *m, uint32_t now, uint16_t range_mm, const Point *fresh);
