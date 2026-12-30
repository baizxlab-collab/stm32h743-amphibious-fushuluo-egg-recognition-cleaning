#pragma once
#include <stdbool.h>
#include <stdint.h>
/* PE5/TIM15 is a low-voltage indicator test, disabled by default.
 * Do not connect a laser. No target-detection path can request this output. */
void Aux_Init(void);
bool Aux_SetDisinfection(bool on, uint32_t now);
bool Aux_IsOn(void);
bool Aux_IsCapable(void);
void Aux_Poll(bool safety_ok, uint32_t now);
void Aux_Off(void);
