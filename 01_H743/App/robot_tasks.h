#pragma once
#include "motion.h"
#include "protocol.h"
#include "zdt_motor.h"
#include "gimbal_home.h"

/* 任务上下文调用。LVGL 按钮与 USART1 共用入口。
 * RUN 只在前方测距有效时使用，须周期续发。复位不恢复旧指令。
 * 使用独立硬件急停，串口 STOP 无法保证掉电、堵转或断线时停机。 */
typedef struct
{
    Mode mode;
    Setpoint request;
    uint16_t distance_mm;
    ZdtResult link;
    bool output_enabled, light, target;
    bool disinfection, disinfection_capable, run_blocked;
    HomeState home_state;
    bool homed, homing, home_fault;
    HomeError home_error;
    bool hall, key1;
    uint32_t home_elapsed_ms, capture_id;
    uint32_t photo_size, photo_age_ms;
    uint8_t upload_state, photo_error, modem_error;
    bool last_upload_ok;
} RobotStatus;
bool Robot_Can(const RobotStatus *status, Protocol_Cmd cmd);
bool Robot_CanValue(const RobotStatus *status, Protocol_Cmd cmd, uint16_t value);
bool Robot_Post(Protocol_Cmd cmd, uint16_t value);
void Robot_UpdateRange(uint16_t mm); /* 0 表示无效，禁止用常量代替传感器 */
void Robot_VisionErrorISR(void);

/* LVGL、遥测分别在独立任务中调用。 */
void Robot_Render(const RobotStatus *status);
void Task_ToF(void *arg);
void Task_MainControl(void *arg);
void Task_LVGL(void *arg);
void Task_Upload(void *arg);
