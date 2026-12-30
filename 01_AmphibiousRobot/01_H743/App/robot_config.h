#pragma once
/* STM32H743IIT6，25 MHz HSE。引脚与 PortfolioH7.ioc 同步。
 * USART1 PA9/10 调试，USART2 PA2/3 云台，USART3 PB10/11 K230，
 * USART6 PC6/7 履带（占用 DCMI D0/D1），UART4 PC10/11 接 L610，UART5 PC12/PD2 接 ESP32。
 * 两组总线各自需要可寻址的多机电气接口，不能并接推挽 TX。
 * 电机输出默认关闭。实机联调前核对轴地址、方向、限位、应答和独立硬件急停。 */
#ifndef ROBOT_MOTOR_OUTPUT
#define ROBOT_MOTOR_OUTPUT 0
#endif
/* PE5/TIM15 is for a low-voltage indicator on the bench only. No laser driver
 * or safety-rated interlock is implemented. Never connect a laser to PE5. */
#ifndef ROBOT_DISINFECTION_OUTPUT
#define ROBOT_DISINFECTION_OUTPUT 0
#endif
#ifndef DISINFECTION_DUTY_PERMILLE
#define DISINFECTION_DUTY_PERMILLE 1000u
#endif
#define DISINFECTION_MAX_MS 2000u

/* USART2 与 USART6 分别使用独立的设备地址空间。 */
#define YAW_ID 1
#define PITCH_ID 2
#define LEFT_ID 1
#define RIGHT_ID 2
#define YAW_SIGN 1
#define PITCH_SIGN (-1)
#define LEFT_SIGN 1
#define RIGHT_SIGN (-1)

/* K230 图像坐标和单帧步长约束。 */
#define IMAGE_W 320
#define IMAGE_H 240
#define DEADBAND_PX 5
#define JUMP_PX 54
#define CONFIRM_PX 12
#define STEP_LIMIT 32
#define STEP_SLEW 6
#define VISION_AGE_MS 300u

/* 运动控制时限与前向测距滞回。 */
#define COMMAND_LEASE_MS 750u
#define RANGE_AGE_MS 250u
#define TURN_MS 350u
#define RESUME_DISTANCE_MM 320u
#define CRITICAL_DISTANCE_MM 120u
#define STOP_DISTANCE_MM 250u
#define GIMBAL_RPM 30u
#define MOTOR_ACC 10u

/* 寻零行程按每转 3200 脉冲计算。实际细分、齿比和可用行程须在台架核定。
 * PB6 上拉，低电平有效。换引脚时同步修改 .ioc 的 HALL_HOME。 */
#define HALL_ACTIVE_LOW 1
#define HOME_DIRECTION 1
#define HOME_SEEK_RPM 4u
#define HOME_SEEK_PULSES 800
#define HOME_RELEASE_PULSES 64
#define HOME_RELEASE_MS 850u
#define HOME_SETTLE_MS 80u
#define HOME_TIMEOUT_MS 5000u

#if CRITICAL_DISTANCE_MM >= STOP_DISTANCE_MM || STOP_DISTANCE_MM >= RESUME_DISTANCE_MM
#error "ToF thresholds must satisfy critical < stop < resume"
#endif
#if HOME_SETTLE_MS >= HOME_RELEASE_MS || HOME_RELEASE_MS >= HOME_TIMEOUT_MS
#error "Homing timeouts must satisfy settle < release < total"
#endif
