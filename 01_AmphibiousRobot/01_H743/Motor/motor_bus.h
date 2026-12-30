#pragma once
#include "motion.h"
#include "zdt_motor.h"
bool MotorBus_Init(void);
ZdtResult MotorBus_Apply(const Setpoint *s, bool active);
ZdtResult MotorBus_Stop(void);
/* Used only by the Hall homing state machine. No chassis axis is driven. */
ZdtResult MotorBus_HomeMove(bool backoff);
ZdtResult MotorBus_HomeStop(void);
ZdtResult MotorBus_HomeZero(void);
