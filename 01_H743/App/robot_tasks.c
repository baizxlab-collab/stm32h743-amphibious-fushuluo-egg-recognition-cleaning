#include "aux_lamp.h"
#include "uplink.h"
#include "camera.h"
#include "robot_tasks.h"
#include "motor_bus.h"
#include "gimbal_home.h"
#include "protocol_parser.h"
#include "uart_rx.h"
#include "usart.h"
#include "main.h"
#include "cmsis_os2.h"
#include "FreeRTOS.h"
#include "task.h"

/* Wire: AA55/command/id/value/CRC. Once checked, keep command/id/value
 * plus the original receive tick in the eight-byte RTOS queue item. */
typedef struct
{
    uint32_t at;
    uint16_t value;
    uint8_t cmd, id;
} Event;
_Static_assert(sizeof(Event) == 8, "command must fit eight bytes");
static bool light;
static osMessageQueueId_t commands, vision;
static volatile bool emergency, stopping, cut_aux, vision_error;
static bool inhibit_run;
static uint32_t stop_at;
static uint8_t rx3;
static uint16_t range;
static uint32_t range_at;
static RobotStatus published;
static GimbalHome home;
static RobotStatus snapshot(void);

static bool hall_active(void)
{
    return HAL_GPIO_ReadPin(HALL_HOME_GPIO_Port, HALL_HOME_Pin) ==
           (HALL_ACTIVE_LOW ? GPIO_PIN_RESET : GPIO_PIN_SET);
}

/* 上位机沿用 AA 55 cmd 00 valueLE16 crcLE16。保留原始命令时间，
 * 防止积压的心跳在出队时延长运行期限。停止请求独立于普通队列。 */
bool Robot_Post(Protocol_Cmd cmd, uint16_t value)
{
    if (cmd == CMD_HALT && value == 0)
    {
        emergency = true;
        return true;
    }
    if (cmd == CMD_DISINFECT_SET && !value)
    {
        cut_aux = true;
        return true;
    }
    if (!commands || emergency || stopping || (cut_aux && cmd != CMD_STOP)) return false;
    RobotStatus s = snapshot();
    if (!Robot_CanValue(&s, cmd, value)) return false;
    if (cmd == CMD_STOP)
    {
        stopping = true;
        return true;
    }
    Event e = {HAL_GetTick(), value, (uint8_t)cmd, 0};
    return osMessageQueuePut(commands, &e, 0, 0) == osOK;
}

void Robot_UpdateRange(uint16_t mm)
{
    taskENTER_CRITICAL();
    range = mm;
    range_at = HAL_GetTick();
    taskEXIT_CRITICAL();
}

void Robot_VisionErrorISR(void)
{
    vision_error = true;
}

void HAL_UART_RxCpltCallback(UART_HandleTypeDef *u)
{
    if (u != &huart3 || !vision) return;
    if (osMessageQueuePut(vision, &rx3, 0, 0) != osOK || HAL_UART_Receive_IT(u, &rx3, 1) != HAL_OK)
        vision_error = true;
}

static bool read_point(Point *latest)
{
    static VisionStream stream;
    static uint32_t last;
    uint32_t now = HAL_GetTick();
    Camera_CheckTimeout();
    if (vision_error)
    {
        emergency = true;
        Camera_Reset();
        HAL_UART_AbortReceive(&huart3);
        osMessageQueueReset(vision);
        stream.used = 0;
        vision_error = false;
        __HAL_UART_SEND_REQ(&huart3, UART_RXDATA_FLUSH_REQUEST);
        if (HAL_UART_Receive_IT(&huart3, &rx3, 1) != HAL_OK) vision_error = true;
        return false;
    }
    if (now - last > 50) stream.used = 0;
    uint8_t b;
    bool fresh = false;
    for (unsigned i = 0; i < 256 && osMessageQueueGet(vision, &b, NULL, 0) == osOK; i++)
    {
        last = now;
        if (Camera_Consume(b))
        {
            stream.used = 0;
            continue;
        }
        if (Vision_Feed(&stream, b, latest)) fresh = true;
    }
    return fresh && !vision_error;
}

static RobotStatus status_of(const Motion *m, ZdtResult link, uint16_t mm, uint32_t now)
{
    CameraInfo c;
    Camera_GetInfo(&c, now);
    return (RobotStatus){.mode = m->mode,
                         .distance_mm = mm,
                         .link = link,
                         .light = light,
                         .output_enabled = ROBOT_MOTOR_OUTPUT != 0,
                         .disinfection = Aux_IsOn(),
                         .disinfection_capable = Aux_IsCapable(),
                         .run_blocked = inhibit_run,
                         .target = m->seen,
                         .home_state = home.state,
                         .homed = home.state == HOME_DONE,
                         .homing = GimbalHome_Active(&home),
                         .home_fault = home.state == HOME_FAULT,
                         .hall = hall_active(),
                         .home_error = home.error,
                         .home_elapsed_ms = home.elapsed,
                         .key1 = HAL_GPIO_ReadPin(KEY1_GPIO_Port, KEY1_Pin) == GPIO_PIN_RESET,
                         .photo_size = c.size,
                         .photo_age_ms = c.age_ms,
                         .photo_error = (uint8_t)c.error,
                         .modem_error = c.modem_error,
                         .upload_state = (uint8_t)c.state,
                         .last_upload_ok = c.last_ok,
                         .capture_id = c.id};
}

static void check_home(Motion *m, ZdtResult *link, bool start)
{
    if (start)
        GimbalHome_Start(&home, HAL_GetTick());
    else
        GimbalHome_Tick(&home, HAL_GetTick());
    if (home.state == HOME_FAULT)
    {
        *link = home.link;
        Motion_Stop(m, FAULT);
        osMessageQueueReset(commands);
    }
}

static void consume(Motion *m, ZdtResult *link, uint16_t mm)
{
    Event e;
    for (unsigned n = 0; n < 12 && !emergency && !stopping && !cut_aux &&
                         osMessageQueueGet(commands, &e, NULL, 0) == osOK;
         n++)
    {
        uint32_t now = HAL_GetTick();
        RobotStatus s = status_of(m, *link, mm, now);
        if (now - e.at >= COMMAND_LEASE_MS || e.id || !Robot_CanValue(&s, e.cmd, e.value))
            continue;
        switch (e.cmd)
        {
        case CMD_LED_SET:
            light = e.value != 0;
            HAL_GPIO_WritePin(LED0_GPIO_Port, LED0_Pin, light ? GPIO_PIN_RESET : GPIO_PIN_SET);
            break;
        case CMD_SNAPSHOT:
            Aux_Off();
            (void)Camera_Request();
            break;
        case CMD_DISINFECT_SET:
            if (!emergency && !stopping && !cut_aux) (void)Aux_SetDisinfection(true, now);
            break;
        case CMD_HOME:
        case CMD_RESET:
            Aux_Off();
            *link = MotorBus_Stop();
            osMessageQueueReset(commands);
            Motion_Stop(m, *link == ZDT_OK ? IDLE : FAULT);
            if (e.cmd == CMD_HOME && *link == ZDT_OK && !emergency && !stopping)
                check_home(m, link, true);
            return;
        case CMD_RUN:
            Aux_Off();
            Motion_Run(m, e.value, e.at);
            break;
        default:
            break;
        }
    }
}

/* A normal stop cancels a homing attempt without inventing a new reference.
 * A pending HALT always wins. No stop may acknowledge a fault or clear HALTED. */
static void service_stop(Motion *m, ZdtResult *link)
{
    Aux_Off();
    osMessageQueueReset(commands);
    cut_aux = false;
    if (!emergency && !stopping) return;
    bool homing = GimbalHome_Active(&home);
    if (homing) GimbalHome_Abort(&home, HAL_GetTick());
    ZdtResult stopped = MotorBus_Stop();
    if (stopped != ZDT_OK) *link = stopped;
    if (homing && home.link != ZDT_OK) *link = home.link;
    if (*link != ZDT_OK || m->mode == FAULT)
        Motion_Stop(m, FAULT);
    else if (emergency || m->mode == HALTED)
        Motion_Stop(m, HALTED);
    else
    {
        if (homing) home = (GimbalHome){.io = home.io, .state = HOME_REQUIRED};
        Motion_Stop(m, IDLE);
        /* Give every operator time to see STOP and abandon held RUN renewals. */
        stop_at = HAL_GetTick();
        inhibit_run = true;
    }
    stopping = false;
    /* Do not lose a HALT arriving during the synchronous motor transaction. */
    if (m->mode == HALTED || m->mode == FAULT) emergency = false;
}

void Task_MainControl(void *arg)
{
    (void)arg;
    Motion m = {0};
    commands = osMessageQueueNew(12, sizeof(Event), NULL);
    vision = osMessageQueueNew(512, sizeof(uint8_t), NULL);
    if (!commands || !vision || !MotorBus_Init()) Error_Handler();
    Aux_Init();
    UartRx_Init();
    if (HAL_UART_Receive_IT(&huart3, &rx3, 1) != HAL_OK) Error_Handler();
    home.io = (HomeIo){hall_active, MotorBus_HomeMove, MotorBus_HomeStop, MotorBus_HomeZero};
    ZdtResult link = MotorBus_Stop();
    if (link != ZDT_OK)
        Motion_Stop(&m, FAULT);
    else if (ROBOT_MOTOR_OUTPUT && !emergency && !stopping)
        check_home(&m, &link, true);
    for (;;)
    {
        Point p;
        bool fresh = read_point(&p);
        taskENTER_CRITICAL();
        uint32_t now = HAL_GetTick();
        uint16_t mm = (now - range_at < RANGE_AGE_MS) ? range : 0;
        taskEXIT_CRITICAL();

        if (inhibit_run && now - stop_at >= COMMAND_LEASE_MS) inhibit_run = false;
        consume(&m, &link, mm);
        if (!emergency && !stopping && GimbalHome_Active(&home)) check_home(&m, &link, false);
        if (emergency || stopping || cut_aux) service_stop(&m, &link);

        now = HAL_GetTick();
        Aux_Poll(!emergency && !stopping && !cut_aux && link == ZDT_OK && m.mode == IDLE &&
                     ROBOT_DISINFECTION_OUTPUT && ROBOT_MOTOR_OUTPUT &&
                     home.state == HOME_DONE &&
                     HAL_GPIO_ReadPin(KEY1_GPIO_Port, KEY1_Pin) == GPIO_PIN_RESET &&
                     !Camera_Busy() && mm > STOP_DISTANCE_MM,
                 now);
        Setpoint target = {0};
        if (home.state == HOME_DONE && !emergency && !stopping)
        {
            target = Motion_Tick(&m, now, mm, fresh ? &p : NULL);
            ZdtResult r = MotorBus_Apply(&target, m.speed != 0);
            if (r != ZDT_OK)
            {
                link = r;
                target = (Setpoint){0};
                Motion_Stop(&m, FAULT);
                home.state = HOME_REQUIRED;
                home.error = HOME_OK;
                osMessageQueueReset(commands);
            }
        }
        RobotStatus next = status_of(&m, link, mm, HAL_GetTick());
        next.request = target;
        taskENTER_CRITICAL();
        published = next;
        taskEXIT_CRITICAL();
        osDelay(pdMS_TO_TICKS(5));
    }
}

static RobotStatus snapshot(void)
{
    taskENTER_CRITICAL();
    RobotStatus s = published;
    taskEXIT_CRITICAL();
    return s;
}

void Task_LVGL(void *arg)
{
    (void)arg;
    for (;;)
    {
        RobotStatus s = snapshot();
        Robot_Render(&s);
        osDelay(pdMS_TO_TICKS(10));
    }
}

void Task_Upload(void *arg)
{
    (void)arg;
    Network_Init();
    for (;;)
    {
        RobotStatus s = snapshot();
        Network_Poll(&s);
        osDelay(pdMS_TO_TICKS(10));
    }
}
