#pragma once
#include "robot_tasks.h"

enum
{
    TELEMETRY_LINE_BYTES = 448, /* PC and ESP32 include the newline in this limit. */
    TELEMETRY_PERIOD_MS = 200,
    REMOTE_FRAME_GAP_MS = 100
};

void Network_Init(void);
void Network_Poll(const RobotStatus *s);
