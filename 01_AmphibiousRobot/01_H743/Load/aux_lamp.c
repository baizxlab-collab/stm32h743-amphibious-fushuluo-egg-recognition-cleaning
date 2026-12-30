#include "aux_lamp.h"
#include "tim.h"
#include "main.h"
#include "robot_config.h"
/* TIM15 200 MHz / 200 / 1000 = 1 kHz. Default off.
 * The software timeout cannot replace a local hardware interlock. */
_Static_assert(DISINFECTION_DUTY_PERMILLE <= 1000u, "PWM range");
static bool ready, on;
static uint32_t started;

void Aux_Off(void)
{
    __HAL_TIM_SET_COMPARE(&htim15, TIM_CHANNEL_1, 0);
    on = false;
}

void Aux_Init(void)
{
    Aux_Off();
    ready = ROBOT_DISINFECTION_OUTPUT &&
            HAL_TIM_PWM_Start(&htim15, TIM_CHANNEL_1) == HAL_OK;
}

bool Aux_IsOn(void) { return on; }

bool Aux_IsCapable(void) { return ready; }

bool Aux_SetDisinfection(bool requested, uint32_t now)
{
    if (!requested)
    {
        Aux_Off();
        return true;
    }
    if (!ready)
    {
        Aux_Off();
        return false;
    }
    if (on) return false; /* A duplicate ON must not extend the original timeout. */
    started = now;
    on = true;
    __HAL_TIM_SET_COMPARE(&htim15, TIM_CHANNEL_1, DISINFECTION_DUTY_PERMILLE);
    return true;
}

void Aux_Poll(bool safety_ok, uint32_t now)
{
    if (!ready || !safety_ok || (on && now - started >= DISINFECTION_MAX_MS))
        Aux_Off();
}
