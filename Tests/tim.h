#pragma once
#define TIM_CHANNEL_1 1
#define HAL_OK 0
#define HAL_TIM_PWM_Start(t, c) HAL_OK
#define __HAL_TIM_SET_COMPARE(t, c, d) (mock_duty = (d))
extern unsigned mock_duty;
